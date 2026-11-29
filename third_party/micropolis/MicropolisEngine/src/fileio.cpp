/* fileio.cpp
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

/** @file fileio.cpp */

////////////////////////////////////////////////////////////////////////


#include "stdafx.h"
#include "micropolis.h"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <ctime>
#include <dirent.h>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <vector>
#ifdef _WIN32
#include <io.h>
#include <random>
#else
#include <unistd.h>
#endif

#ifdef _WIN32
// Windows: city paths are UTF-8 (SDL hands them over that way). Convert
// for the wide-character file APIs so non-ASCII folders work without
// depending on the process code page.
namespace {
std::wstring mp_widen(const std::string &utf8)
{
    if (utf8.empty()) {
        return std::wstring();
    }
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), NULL, 0);
    std::wstring out((size_t)(n > 0 ? n : 0), L'\0');
    if (n > 0) {
        MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), &out[0], n);
    }
    return out;
}

int mp_stat(const std::string &path, struct _stat64 *st)
{
    return _wstat64(mp_widen(path).c_str(), st);
}

int mp_unlink(const std::string &path)
{
    return _wunlink(mp_widen(path).c_str());
}
} // namespace
#endif


////////////////////////////////////////////////////////////////////////


#ifdef IS_INTEL

/**
 * Convert an array of short values between MAC and Intel endian formats.
 * @param buf Array with shorts.
 * @param len Number of short values in the array.
 */
#define SWAP_SHORTS(buf, len)        swap_shorts(buf, len)

/**
 * Convert an array of long values between MAC and Intel endian formats.
 * @param buf Array with longs.
 * @param len Number of long values in the array.
 */
#define HALF_SWAP_LONGS(buf, len)    half_swap_longs(buf, len)

/**
 * Swap upper and lower byte of all shorts in the array.
 * @param buf Array with shorts.
 * @param len Number of short values in the array.
 */
static void swap_shorts(short *buf, int len)
{
    int i;

    /* Flip bytes in each short! */
    for (i = 0; i < len; i++) {
        *buf = ((*buf & 0xFF) <<8) | ((*buf &0xFF00) >>8);
        buf++;
    }
}


/**
 * Swap upper and lower words of all longs in the array.
 * @param buf Array with longs.
 * @param len Number of long values in the array.
 */
static void __attribute__((unused)) half_swap_longs(long *buf, int len)
{
    int i;

    /* Flip bytes in each long! */
    for (i = 0; i < len; i++) {
        long l = *buf;
        *buf =
            ((l & 0x0000ffff) << 16) |
            ((l & 0xffff0000) >> 16);
        buf++;
    }
}


#else


/**
 * Convert an array of short values between MAC and MAC endian formats.
 * @param buf Array with shorts.
 * @param len Number of short values in the array.
 * @note This version does not change anything since the data is already in the
 *       correct format.
 */
#define SWAP_SHORTS(buf, len)

/**
 * Convert an array of long values between MAC and MAC endian formats.
 * @param buf Array with longs.
 * @param len Number of long values in the array.
 * @note This version does not change anything since the data is already in the
 *       correct format.
 */
#define HALF_SWAP_LONGS(buf, len)


#endif

/**
 * Save an array of short values from memory to file.
 *
 * Convert to the correct endianness first, if necessary.
 * @param buf Buffer containing the short values to save.
 * @param len Number of short values to save.
 * @param f   File handle of the file to save to.
 * @return Save was succesfull.
 */
static bool save_short(short *buf, int len, FILE *f)
{
    SWAP_SHORTS(buf, len);        /* to MAC */

    // A short write used to return with the buffer still in Mac order,
    // so the live map and history stayed scrambled after a full disk.
    const bool ok = (int)fwrite(buf, sizeof(short), len, f) == len;

    SWAP_SHORTS(buf, len);        /* back to intel */

    return ok;
}

/**
 * Classic .cty files store a 32-bit value in exactly two shorts, with the
 * 16-bit halves swapped (the Mac long the original saver wrote). Quad is
 * 8 bytes on this build, so writing one also covered the next two shorts.
 * A value outside the signed 32-bit range is saturated. Wrapping it would
 * turn a treasury above $2,147,483,647 into debt for any reader that only
 * knows the classic field. The full Quad is also written in the LCW1 trailer.
 */
static Quad clamp_mac_long(Quad value)
{
    if (value > 2147483647LL) {
        return 2147483647LL;
    }
    if (value < -2147483648LL) {
        return -2147483648LL;
    }
    return value;
}

static void put_mac_long(short *slot, Quad value)
{
    value = clamp_mac_long(value);
    const unsigned int bits = (unsigned int)(int)value;
    const unsigned int swapped = ((bits & 0xffffu) << 16) | (bits >> 16);
    slot[0] = (short)(swapped & 0xffffu);
    slot[1] = (short)((swapped >> 16) & 0xffffu);
}

static Quad get_mac_long(const short *slot)
{
    const unsigned int low = (unsigned short)slot[0];
    const unsigned int high = (unsigned short)slot[1];
    const unsigned int swapped = low | (high << 16);
    const unsigned int bits = ((swapped & 0xffffu) << 16) | (swapped >> 16);
    return (Quad)(int)bits;
}

static const char kCityNameMagic[4] = {'L', 'C', 'N', '1'};

static bool write_city_name(FILE *f, const std::string &name)
{
    unsigned int len = (unsigned int)name.size();
    if (len > 200u) {
        len = 200u;
    }
    if (fwrite(kCityNameMagic, 1, 4, f) != 4) {
        return false;
    }
    const unsigned char le[2] = {
        (unsigned char)(len & 0xffu),
        (unsigned char)((len >> 8) & 0xffu),
    };
    if (fwrite(le, 1, 2, f) != 2) {
        return false;
    }
    if (len > 0 && fwrite(name.data(), 1, len, f) != len) {
        return false;
    }
    return true;
}

// A real city is about 27 KB. 4 MB leaves room for a damaged trailer and
// still refuses a truncated disk image or a multi-gigabyte file.
static const long kMaxCityFileBytes = 4L * 1024L * 1024L;

static bool read_entire_file(FILE *f, std::vector<unsigned char> &data, bool &too_large)
{
    too_large = false;
    if (fseek(f, 0L, SEEK_END) != 0) {
        return false;
    }
    const long size = ftell(f);
    if (size < 0 || fseek(f, 0L, SEEK_SET) != 0) {
        return false;
    }
    if (size > kMaxCityFileBytes) {
        too_large = true;
        return false;
    }
    data.resize(static_cast<std::size_t>(size));
    if (size == 0) {
        return true;
    }
    return fread(data.data(), 1, data.size(), f) == data.size();
}

static bool take_shorts(const std::vector<unsigned char> &data, std::size_t &off, short *buf, int count)
{
    const std::size_t bytes = static_cast<std::size_t>(count) * sizeof(short);
    if (off + bytes > data.size()) {
        return false;
    }
    std::memcpy(buf, data.data() + off, bytes);
    off += bytes;
    SWAP_SHORTS(buf, count);
    return true;
}

static bool read_city_name_at(const unsigned char *bytes, std::size_t avail, std::string &name,
                              std::size_t *used)
{
    if (bytes == NULL || avail < 6) {
        return false;
    }
    if (bytes[0] != kCityNameMagic[0] || bytes[1] != kCityNameMagic[1] ||
        bytes[2] != kCityNameMagic[2] || bytes[3] != kCityNameMagic[3]) {
        return false;
    }
    const unsigned int len = (unsigned int)bytes[4] | ((unsigned int)bytes[5] << 8);
    if (len > 200u || static_cast<std::size_t>(6 + len) > avail) {
        return false;
    }
    name.assign(reinterpret_cast<const char *>(bytes + 6), len);
    if (used != NULL) {
        *used = static_cast<std::size_t>(6 + len);
    }
    return true;
}

static const char kCashFlowMagic[4] = {'L', 'C', 'F', '1'};

static bool write_cash_flow_history(FILE *f, const Micropolis *sim)
{
    if (fwrite(kCashFlowMagic, 1, 4, f) != 4) {
        return false;
    }
    const int count = HISTORY_LENGTH / 2;
    for (int i = 0; i < count; i++) {
        unsigned long long bits = (unsigned long long)(long long)sim->cashFlowHist[i];
        unsigned char bytes[8];
        for (int b = 0; b < 8; b++) {
            bytes[b] = (unsigned char)(bits & 0xffu);
            bits >>= 8;
        }
        if (fwrite(bytes, 1, 8, f) != 8) {
            return false;
        }
    }
    if (fwrite(sim->cashFlowExact, 1, (size_t)count, f) != (size_t)count) {
        return false;
    }
    return true;
}

static std::size_t cash_flow_trailer_bytes()
{
    const int count = HISTORY_LENGTH / 2;
    return 4 + (std::size_t)count * 8 + (std::size_t)count;
}

static bool read_cash_flow_history(Micropolis *sim, const unsigned char *bytes, std::size_t avail)
{
    const int count = HISTORY_LENGTH / 2;
    const std::size_t need = cash_flow_trailer_bytes();
    if (bytes == NULL || avail < need) {
        return false;
    }
    if (bytes[0] != kCashFlowMagic[0] || bytes[1] != kCashFlowMagic[1] ||
        bytes[2] != kCashFlowMagic[2] || bytes[3] != kCashFlowMagic[3]) {
        return false;
    }
    const unsigned char *cursor = bytes + 4;
    for (int i = 0; i < count; i++) {
        unsigned long long bits = 0;
        for (int b = 7; b >= 0; b--) {
            bits = (bits << 8) | cursor[b];
        }
        cursor += 8;
        sim->cashFlowHist[i] = (Quad)(long long)bits;
    }
    std::memcpy(sim->cashFlowExact, cursor, (size_t)count);
    return true;
}

/**
 * Wide city trailer, magic "LCW1".
 *
 * Appended after the classic 27120-byte body, the optional city-name
 * trailer ("LCN1"), and the optional cash-flow trailer ("LCF1"). Classic
 * saves and the eight scenario files omit it. The loader then uses the
 * classic fields: miscHist[50..51] for the treasury and miscHist[2..4]
 * for the census. miscHist[64] is the disasters flag and is not used here.
 *
 * Little-endian:
 *   char magic[4] = { 'L','C','W','1' }
 *   uint16 version = 1
 *   uint16 flags
 *     bit 0  totalFunds follows (int64). The classic Mac long is saturated
 *            to [-2147483648, 2147483647] and is never a wrapped debt.
 *     bit 1  census follows: resPop, comPop, indPop (int64 each). The
 *            classic shorts in miscHist[2..4] and the history samples are
 *            saturated to [-32768, 32767].
 *     bit 2  last January follows: taxFund, roadFund, policeFund, fireFund
 *            (int64 each). Absent means the file has no tax receipt.
 *   int64 fields for the bits that are set, in the order above.
 */
static const char kWideCityMagic[4] = {'L', 'C', 'W', '1'};
static const unsigned int kWideFlagFunds = 1u;
static const unsigned int kWideFlagCensus = 2u;
static const unsigned int kWideFlagReceipt = 4u;

static void write_le_u16(unsigned char *out, unsigned int value)
{
    out[0] = (unsigned char)(value & 0xffu);
    out[1] = (unsigned char)((value >> 8) & 0xffu);
}

static void write_le_i64(unsigned char *out, Quad value)
{
    unsigned long long bits = (unsigned long long)(long long)value;
    for (int b = 0; b < 8; b++) {
        out[b] = (unsigned char)(bits & 0xffu);
        bits >>= 8;
    }
}

static unsigned int read_le_u16(const unsigned char *in)
{
    return (unsigned int)in[0] | ((unsigned int)in[1] << 8);
}

static Quad read_le_i64(const unsigned char *in)
{
    unsigned long long bits = 0;
    for (int b = 7; b >= 0; b--) {
        bits = (bits << 8) | in[b];
    }
    return (Quad)(long long)bits;
}

static bool write_wide_city(FILE *f, const Micropolis *sim, Quad funds)
{
    unsigned int flags = kWideFlagFunds | kWideFlagCensus;
    if (sim->taxReceiptKnown) {
        flags |= kWideFlagReceipt;
    }
    unsigned char header[8];
    header[0] = (unsigned char)kWideCityMagic[0];
    header[1] = (unsigned char)kWideCityMagic[1];
    header[2] = (unsigned char)kWideCityMagic[2];
    header[3] = (unsigned char)kWideCityMagic[3];
    write_le_u16(header + 4, 1);
    write_le_u16(header + 6, flags);
    if (fwrite(header, 1, 8, f) != 8) {
        return false;
    }
    unsigned char number[8];
    write_le_i64(number, funds);
    if (fwrite(number, 1, 8, f) != 8) {
        return false;
    }
    const Quad census[3] = {sim->resPop, sim->comPop, sim->indPop};
    for (int i = 0; i < 3; i++) {
        write_le_i64(number, census[i]);
        if (fwrite(number, 1, 8, f) != 8) {
            return false;
        }
    }
    if ((flags & kWideFlagReceipt) != 0) {
        const Quad receipt[4] = {sim->taxFund, sim->roadFund, sim->policeFund, sim->fireFund};
        for (int i = 0; i < 4; i++) {
            write_le_i64(number, receipt[i]);
            if (fwrite(number, 1, 8, f) != 8) {
                return false;
            }
        }
    }
    return true;
}

static void clear_wide_city(Micropolis *sim)
{
    sim->wideFundsValid = false;
    sim->wideFundsValue = 0;
    sim->wideCensusValid = false;
    sim->wideResPop = 0;
    sim->wideComPop = 0;
    sim->wideIndPop = 0;
    sim->wideReceiptValid = false;
    sim->wideTaxFund = 0;
    sim->wideRoadFund = 0;
    sim->widePoliceFund = 0;
    sim->wideFireFund = 0;
    sim->taxReceiptKnown = false;
}

// C-2 (round 9): the wide trailer is plain 64-bit numbers. A corrupted file
// can put anything there, and evaluate.cpp multiplies the census, so clamp
// to ranges far beyond any real 120x100 city but well inside 64 bits.
static const long long kWideMaxFunds = 1000000000000LL;     // 1e12

// 64-bit money for load errors: "-$1,520,143,731", never "$-1520143731".
static std::string format_funds(long long value)
{
    const bool neg = value < 0;
    unsigned long long mag;
    if (neg) {
        mag = static_cast<unsigned long long>(-(value + 1)) + 1ull;
    } else {
        mag = static_cast<unsigned long long>(value);
    }
    const std::string digits = std::to_string(mag);
    std::string grouped;
    grouped.reserve(digits.size() + digits.size() / 3);
    int count = 0;
    for (int i = static_cast<int>(digits.size()) - 1; i >= 0; --i) {
        if (count > 0 && count % 3 == 0) {
            grouped.push_back(',');
        }
        grouped.push_back(digits[static_cast<std::size_t>(i)]);
        ++count;
    }
    std::reverse(grouped.begin(), grouped.end());
    return (neg ? std::string("-$") : std::string("$")) + grouped;
}
static const long long kWideMaxPopulation = 10000000LL;     // 1e7 per class
static const long long kWideMaxReceipt = 1000000000000LL;   // 1e12

static Quad clamp_wide(long long value, long long lo, long long hi)
{
    if (value < lo) {
        return (Quad)lo;
    }
    if (value > hi) {
        return (Quad)hi;
    }
    return (Quad)value;
}

// How many bytes a version-1 LCW1 trailer occupies, or 0 when these bytes
// are not that trailer. The marina list, when present, starts immediately
// after this span.
static std::size_t wide_city_span(const unsigned char *bytes, std::size_t avail)
{
    if (bytes == NULL || avail < 8) {
        return 0;
    }
    if (bytes[0] != kWideCityMagic[0] || bytes[1] != kWideCityMagic[1] ||
        bytes[2] != kWideCityMagic[2] || bytes[3] != kWideCityMagic[3]) {
        return 0;
    }
    if (read_le_u16(bytes + 4) != 1) {
        return 0;
    }
    const unsigned int flags = read_le_u16(bytes + 6);
    std::size_t need = 8;
    if ((flags & kWideFlagFunds) != 0) {
        need += 8;
    }
    if ((flags & kWideFlagCensus) != 0) {
        need += 24;
    }
    if ((flags & kWideFlagReceipt) != 0) {
        need += 32;
    }
    if (avail < need) {
        return 0;
    }
    return need;
}

static bool read_wide_city(Micropolis *sim, const unsigned char *bytes, std::size_t avail)
{
    if (bytes == NULL || avail < 8) {
        return false;
    }
    if (bytes[0] != kWideCityMagic[0] || bytes[1] != kWideCityMagic[1] ||
        bytes[2] != kWideCityMagic[2] || bytes[3] != kWideCityMagic[3]) {
        return false;
    }
    const unsigned int version = read_le_u16(bytes + 4);
    const unsigned int flags = read_le_u16(bytes + 6);
    if (version != 1) {
        return false;
    }
    std::size_t need = 8;
    if ((flags & kWideFlagFunds) != 0) {
        need += 8;
    }
    if ((flags & kWideFlagCensus) != 0) {
        need += 24;
    }
    if ((flags & kWideFlagReceipt) != 0) {
        need += 32;
    }
    if (avail < need) {
        return false;
    }
    const unsigned char *cursor = bytes + 8;
    if ((flags & kWideFlagFunds) != 0) {
        sim->wideFundsValue = clamp_wide(read_le_i64(cursor), -kWideMaxFunds, kWideMaxFunds);
        sim->wideFundsValid = true;
        cursor += 8;
    }
    if ((flags & kWideFlagCensus) != 0) {
        sim->wideResPop = clamp_wide(read_le_i64(cursor), 0, kWideMaxPopulation);
        sim->wideComPop = clamp_wide(read_le_i64(cursor + 8), 0, kWideMaxPopulation);
        sim->wideIndPop = clamp_wide(read_le_i64(cursor + 16), 0, kWideMaxPopulation);
        sim->wideCensusValid = true;
        cursor += 24;
    }
    if ((flags & kWideFlagReceipt) != 0) {
        sim->wideTaxFund = clamp_wide(read_le_i64(cursor), 0, kWideMaxReceipt);
        sim->wideRoadFund = clamp_wide(read_le_i64(cursor + 8), 0, kWideMaxReceipt);
        sim->widePoliceFund = clamp_wide(read_le_i64(cursor + 16), 0, kWideMaxReceipt);
        sim->wideFireFund = clamp_wide(read_le_i64(cursor + 24), 0, kWideMaxReceipt);
        sim->wideReceiptValid = true;
    }
    return true;
}

// Marina dock shoreline, magic "LCM1", appended after LCW1.
// Little-endian:
//   char magic[4] = { 'L','C','M','1' }
//   uint16 version = 1
//   uint16 count
//   count times: uint16 x, uint16 y, uint16 map word
// The map word is the shoreline tile the dock covered. Bulldoze writes it
// back. A save with no covered shoreline omits the trailer.
static const char kMarinaDockMagic[4] = {'L', 'C', 'M', '1'};

static bool dock_note_current(const Micropolis *sim, const Micropolis::MarinaDock &note)
{
    if (note.x >= WORLD_W || note.y >= WORLD_H) {
        return false;
    }
    const int tile = sim->map[note.x][note.y] & LOMASK;
    if (tile == SPECIAL_BODY) {
        return true;
    }
    // A crash paints the dock as a tiny explosion and only later turns
    // that cell into rubble. Autosave runs while the explosion is still
    // playing. Dropping the note then forgets the shoreline.
    if (tile >= TINYEXP && tile <= LASTTINYEXP) {
        return true;
    }
    if (tile >= FIRE && tile <= LASTFIRE) {
        return true;
    }
    return tile >= RUBBLE && tile <= LASTRUBBLE;
}

static bool write_marina_dock(FILE *f, Micropolis *sim)
{
    std::vector<Micropolis::MarinaDock> kept;
    kept.reserve(sim->marinaDock.size());
    for (const Micropolis::MarinaDock &note : sim->marinaDock) {
        if (dock_note_current(sim, note)) {
            kept.push_back(note);
        }
    }
    sim->marinaDock.swap(kept);
    if (sim->marinaDock.empty()) {
        return true;
    }
    if (sim->marinaDock.size() > 0xffffu) {
        return false;
    }
    unsigned char header[8];
    header[0] = (unsigned char)kMarinaDockMagic[0];
    header[1] = (unsigned char)kMarinaDockMagic[1];
    header[2] = (unsigned char)kMarinaDockMagic[2];
    header[3] = (unsigned char)kMarinaDockMagic[3];
    write_le_u16(header + 4, 1);
    write_le_u16(header + 6, (unsigned int)sim->marinaDock.size());
    if (fwrite(header, 1, 8, f) != 8) {
        return false;
    }
    for (const Micropolis::MarinaDock &note : sim->marinaDock) {
        unsigned char row[6];
        write_le_u16(row, note.x);
        write_le_u16(row + 2, note.y);
        write_le_u16(row + 4, note.tile);
        if (fwrite(row, 1, 6, f) != 6) {
            return false;
        }
    }
    return true;
}

static bool read_marina_dock(Micropolis *sim, const unsigned char *bytes, std::size_t avail)
{
    if (bytes == NULL || avail < 8) {
        return false;
    }
    if (bytes[0] != kMarinaDockMagic[0] || bytes[1] != kMarinaDockMagic[1] ||
        bytes[2] != kMarinaDockMagic[2] || bytes[3] != kMarinaDockMagic[3]) {
        return false;
    }
    if (read_le_u16(bytes + 4) != 1) {
        return false;
    }
    const unsigned int count = read_le_u16(bytes + 6);
    if (count > (unsigned int)(WORLD_W * WORLD_H)) {
        return false;
    }
    if (avail < 8 + (std::size_t)count * 6) {
        return false;
    }
    sim->marinaDock.clear();
    const unsigned char *cursor = bytes + 8;
    for (unsigned int i = 0; i < count; ++i) {
        Micropolis::MarinaDock note;
        note.x = (unsigned short)read_le_u16(cursor);
        note.y = (unsigned short)read_le_u16(cursor + 2);
        note.tile = (unsigned short)read_le_u16(cursor + 4);
        cursor += 6;
        if (note.x >= WORLD_W || note.y >= WORLD_H) {
            continue;
        }
        sim->marinaDock.push_back(note);
    }
    return true;
}

// City 2 lasting disasters, magic "LCD1", appended after LCM1 (or LCW1
// when there is no dock trailer). Little-endian:
//   char magic[4] = { 'L','C','D','1' }
//   uint16 version = 3
//   uint16 payload bytes (76 + 2 * zoneCount, plus WORLD_W * WORLD_H
//                         when zoneCount > 0, plus kRiotFireBytes on
//                         version 3)
//   int32 x 19: riotPeak, riotSteps, riotTotal, zoneCount, zoneClock,
//               lionActive, lionX, lionY, lionDir, lionSteps, lionMealClock,
//               lionEaten, lionHomeX, lionHomeY, lionRng, prisonCrime,
//               prisonX, prisonY, prisonSteps
//   zoneCount times: uint8 x, uint8 y of the block's first tile
//   when zoneCount > 0: zoneTile, one byte per tile, column by column
//                       (x outer, y inner)
//   version 3: packed riotFire bits, bit (x * WORLD_H + y),
//              kRiotFireBytes long
// Version 1 (never released) kept 8x8 police-map blocks; it loads as a
// city with nothing active. Version 2 is the same fields without the
// riot-fire bits. A city with nothing active (and no riot fires, and no
// San Diego lion record) omits the trailer, so its file is the same as
// before. Older builds skip it: they only look for LCM1 at that spot.
static const char kEventsMagic[4] = {'L', 'C', 'D', '1'};
static const unsigned int kEventsFields = 19;
static const unsigned int kEventsVersion = 3;
static const unsigned int kRiotFireBytes = (WORLD_W * WORLD_H + 7u) / 8u;

static unsigned riot_fire_bit(int x, int y)
{
    return (unsigned)x * (unsigned)WORLD_H + (unsigned)y;
}

static bool tile_is_fire(const Micropolis *sim, int x, int y)
{
    const MapTile tile = sim->map[x][y] & LOMASK;
    return tile >= FIREBASE && tile <= LASTFIRE;
}

static void pack_riot_fires(const Micropolis *sim, unsigned char *bits)
{
    std::memset(bits, 0, kRiotFireBytes);
    const CityEvents &e = sim->cityEvents;
    for (int x = 0; x < WORLD_W; ++x) {
        for (int y = 0; y < WORLD_H; ++y) {
            if (e.riotFire[x][y] == 0 || !tile_is_fire(sim, x, y)) {
                continue;
            }
            const unsigned i = riot_fire_bit(x, y);
            bits[i / 8] = (unsigned char)(bits[i / 8] | (unsigned char)(1u << (i % 8)));
        }
    }
}

static void unpack_riot_fires(CityEvents &e, const unsigned char *bits)
{
    std::memset(e.riotFire, 0, sizeof(e.riotFire));
    for (int x = 0; x < WORLD_W; ++x) {
        for (int y = 0; y < WORLD_H; ++y) {
            const unsigned i = riot_fire_bit(x, y);
            if ((bits[i / 8] & (unsigned char)(1u << (i % 8))) != 0) {
                e.riotFire[x][y] = 1;
            }
        }
    }
}


static void write_le_i32(unsigned char *out, int value)
{
    const unsigned int v = (unsigned int)value;
    out[0] = (unsigned char)(v & 0xff);
    out[1] = (unsigned char)((v >> 8) & 0xff);
    out[2] = (unsigned char)((v >> 16) & 0xff);
    out[3] = (unsigned char)((v >> 24) & 0xff);
}

static int read_le_i32(const unsigned char *in)
{
    const unsigned int v = (unsigned int)in[0] | ((unsigned int)in[1] << 8) | ((unsigned int)in[2] << 16) |
                           ((unsigned int)in[3] << 24);
    return (int)v;
}

static bool events_active(const CityEvents &e)
{
    return e.riotSteps > 0 || e.zoneCount > 0 || e.lionActive != 0 || e.prisonSteps > 0;
}

static bool write_city_events(FILE *f, const Micropolis *sim)
{
    const CityEvents &e = sim->cityEvents;
    // The San Diego scenario's goal asks whether the police caught the lion
    // (lionSteps), so a San Diego city keeps the trailer once it got out.
    // Portland's goal asks whether riot fires are still burning, so a city
    // with those flags set also keeps the trailer after the riot itself ends.
    const bool san_diego_lion = sim->scenario == SC_SAN_DIEGO && e.lionSteps > 0;
    if (!events_active(e) && !san_diego_lion && sim->riotFiresBurning() == 0) {
        return true;
    }
    const int zones = e.zoneCount < 0 ? 0 : (e.zoneCount > CityEvents::kMaxZoneBlocks ? CityEvents::kMaxZoneBlocks
                                                                                      : e.zoneCount);
    const int fields[kEventsFields] = {e.riotPeak,   e.riotSteps,  e.riotTotal,     zones,         e.zoneClock,
                                       e.lionActive, e.lionX,      e.lionY,         e.lionDir,     e.lionSteps,
                                       e.lionMealClock, e.lionEaten, e.lionHomeX,   e.lionHomeY,   (int)e.lionRng,
                                       e.prisonCrime, e.prisonX,   e.prisonY,       e.prisonSteps};
    const unsigned int tiles = zones > 0 ? (unsigned int)(WORLD_W * WORLD_H) : 0u;
    const unsigned int payload = kEventsFields * 4 + (unsigned int)zones * 2 + tiles + kRiotFireBytes;
    std::vector<unsigned char> bytes(8 + payload);
    for (int i = 0; i < 4; ++i) {
        bytes[i] = (unsigned char)kEventsMagic[i];
    }
    write_le_u16(bytes.data() + 4, kEventsVersion);
    write_le_u16(bytes.data() + 6, payload);
    for (unsigned int i = 0; i < kEventsFields; ++i) {
        write_le_i32(bytes.data() + 8 + i * 4, fields[i]);
    }
    for (int i = 0; i < zones; ++i) {
        bytes[8 + kEventsFields * 4 + i * 2] = e.zoneBlock[i][0];
        bytes[8 + kEventsFields * 4 + i * 2 + 1] = e.zoneBlock[i][1];
    }
    if (tiles > 0) {
        unsigned char *out = bytes.data() + 8 + kEventsFields * 4 + zones * 2;
        for (int x = 0; x < WORLD_W; ++x) {
            for (int y = 0; y < WORLD_H; ++y) {
                *out++ = e.zoneTile[x][y];
            }
        }
    }
    pack_riot_fires(sim, bytes.data() + 8 + kEventsFields * 4 + zones * 2 + tiles);
    return fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
}

// Bytes the LCM1 trailer at bytes takes, or 0 when there is none.
static std::size_t marina_dock_span(const unsigned char *bytes, std::size_t avail)
{
    if (bytes == NULL || avail < 8 || std::memcmp(bytes, kMarinaDockMagic, 4) != 0) {
        return 0;
    }
    const std::size_t span = 8 + (std::size_t)read_le_u16(bytes + 6) * 6;
    return span <= avail ? span : 0;
}

static bool read_city_events(Micropolis *sim, const unsigned char *bytes, std::size_t avail)
{
    if (bytes == NULL || avail < 8 || std::memcmp(bytes, kEventsMagic, 4) != 0) {
        return false;
    }
    // Version 1 (8x8 police-map blocks) was never released; a file with it
    // loads as a city with no disasters running. Version 2 is the events
    // without the riot-fire bits; version 3 adds them.
    const unsigned int version = read_le_u16(bytes + 4);
    if (version != 2 && version != 3) {
        return false;
    }
    const unsigned int payload = read_le_u16(bytes + 6);
    if (payload < kEventsFields * 4 || avail < 8 + (std::size_t)payload) {
        return false;
    }
    int f[kEventsFields];
    for (unsigned int i = 0; i < kEventsFields; ++i) {
        f[i] = read_le_i32(bytes + 8 + i * 4);
    }
    const int zones = f[3];
    const unsigned int tiles = zones > 0 ? (unsigned int)(WORLD_W * WORLD_H) : 0u;
    const unsigned int fire_bytes = version >= 3 ? kRiotFireBytes : 0u;
    if (zones < 0 || zones > CityEvents::kMaxZoneBlocks ||
        payload < kEventsFields * 4 + (unsigned int)zones * 2 + tiles + fire_bytes) {
        return false;
    }
    CityEvents e;
    std::memset(&e, 0, sizeof(e));
    e.riotPeak = f[0];
    e.riotSteps = f[1];
    e.riotTotal = f[2];
    e.zoneCount = zones;
    e.zoneClock = f[4];
    e.lionActive = f[5] != 0 ? 1 : 0;
    e.lionX = f[6];
    e.lionY = f[7];
    e.lionDir = f[8] & 3;
    e.lionSteps = f[9];
    e.lionMealClock = f[10];
    e.lionEaten = f[11];
    e.lionHomeX = f[12];
    e.lionHomeY = f[13];
    e.lionRng = (unsigned int)f[14];
    e.prisonCrime = f[15];
    e.prisonX = f[16];
    e.prisonY = f[17];
    e.prisonSteps = f[18];
    if (zones > 0) {
        const unsigned char *in = bytes + 8 + kEventsFields * 4 + zones * 2;
        int top = 0;
        for (int x = 0; x < WORLD_W; ++x) {
            for (int y = 0; y < WORLD_H; ++y) {
                const unsigned char v = *in++;
                if (v != CityEvents::kZoneStreet && v > zones) {
                    return false;
                }
                e.zoneTile[x][y] = v;
                if (v != CityEvents::kZoneStreet && v > top) {
                    top = v;
                }
            }
        }
        for (int i = 0; i < zones; ++i) {
            e.zoneBlock[i][0] = bytes[8 + kEventsFields * 4 + i * 2];
            e.zoneBlock[i][1] = bytes[8 + kEventsFields * 4 + i * 2 + 1];
        }
        // A block with no tiles left would never shrink away; trust the map.
        e.zoneCount = top;
        if (top == 0) {
            std::memset(e.zoneTile, 0, sizeof(e.zoneTile));
        }
    }
    if (e.lionX < 0 || e.lionX >= WORLD_W * 16 || e.lionY < 0 || e.lionY >= WORLD_H * 16) {
        e.lionActive = 0;
    }
    if (fire_bytes > 0) {
        unpack_riot_fires(e, bytes + 8 + kEventsFields * 4 + zones * 2 + tiles);
    }
    sim->cityEvents = e;
    return true;
}

// Bytes the LCD1 trailer at bytes takes, or 0 when there is none.
static std::size_t events_span(const unsigned char *bytes, std::size_t avail)
{
    if (bytes == NULL || avail < 8 || std::memcmp(bytes, kEventsMagic, 4) != 0) {
        return 0;
    }
    const std::size_t span = 8 + (std::size_t)read_le_u16(bytes + 6);
    return span <= avail ? span : 0;
}

// Land value, pollution, crime and terrain density as they stood at save
// time. Magic "LCS1", after LCD1 and before LCV1. Little-endian:
//   char magic[4] = { 'L','C','S','1' }
//   uint16 version = 1 or 2
//   uint16 payload
//   int16 crimeAverage, landValueAverage, pollutionAverage, reserved
//   landValueMap, pollutionDensityMap, crimeRateMap (MapByte2, getBase order)
//   terrainDensityMap (MapByte4, getBase order)
//   version 2 also has trafficDensityMap, populationDensityMap (MapByte2)
//   and rateOfGrowthMap (MapShort8, host byte order like the other maps).
// A file without it (older saves) is settled again after load.
// Version-1 files still load; the extra maps stay from doSimInit / empty.
static const char kScanMapsMagic[4] = {'L', 'C', 'S', '1'};
static const unsigned int kScanMapsVersion = 2;
static const unsigned int kScanMapsVersionLegacy = 1;

static unsigned scan_map2_bytes(const Micropolis *sim)
{
    return (unsigned)(sim->landValueMap.MAP_W * sim->landValueMap.MAP_H);
}

static unsigned scan_map4_bytes(const Micropolis *sim)
{
    return (unsigned)(sim->terrainDensityMap.MAP_W * sim->terrainDensityMap.MAP_H);
}

static unsigned scan_growth_bytes(const Micropolis *sim)
{
    return (unsigned)(sim->rateOfGrowthMap.MAP_W * sim->rateOfGrowthMap.MAP_H * (int)sizeof(short));
}

static unsigned scan_power_bytes(const Micropolis *sim)
{
    return (unsigned)(sim->powerGridMap.MAP_W * sim->powerGridMap.MAP_H);
}

static unsigned scan_maps_payload(const Micropolis *sim, unsigned int version)
{
    const unsigned map2 = scan_map2_bytes(sim);
    const unsigned map4 = scan_map4_bytes(sim);
    unsigned payload = 8 + 3 * map2 + map4;
    if (version >= 2) {
        payload += 2 * map2 + scan_growth_bytes(sim) + scan_power_bytes(sim);
    }
    return payload;
}

static bool write_scan_maps(FILE *f, const Micropolis *sim)
{
    const unsigned map2 = scan_map2_bytes(sim);
    const unsigned map4 = scan_map4_bytes(sim);
    const unsigned growth = scan_growth_bytes(sim);
    const unsigned payload = scan_maps_payload(sim, kScanMapsVersion);
    std::vector<unsigned char> bytes(8 + payload);
    for (int i = 0; i < 4; ++i) {
        bytes[i] = (unsigned char)kScanMapsMagic[i];
    }
    write_le_u16(bytes.data() + 4, kScanMapsVersion);
    write_le_u16(bytes.data() + 6, payload);
    write_le_u16(bytes.data() + 8, (unsigned short)sim->crimeAverage);
    write_le_u16(bytes.data() + 10, (unsigned short)sim->landValueAverage);
    write_le_u16(bytes.data() + 12, (unsigned short)sim->pollutionAverage);
    write_le_u16(bytes.data() + 14, 0);
    unsigned char *out = bytes.data() + 16;
    Micropolis *mut = const_cast<Micropolis *>(sim);
    std::memcpy(out, mut->landValueMap.getBase(), map2); out += map2;
    std::memcpy(out, mut->pollutionDensityMap.getBase(), map2); out += map2;
    std::memcpy(out, mut->crimeRateMap.getBase(), map2); out += map2;
    std::memcpy(out, mut->terrainDensityMap.getBase(), map4); out += map4;
    std::memcpy(out, mut->trafficDensityMap.getBase(), map2); out += map2;
    std::memcpy(out, mut->populationDensityMap.getBase(), map2); out += map2;
    std::memcpy(out, mut->rateOfGrowthMap.getBase(), growth); out += growth;
    std::memcpy(out, mut->powerGridMap.getBase(), scan_power_bytes(sim));
    return fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
}

static bool read_scan_maps(Micropolis *sim, const unsigned char *bytes, std::size_t avail)
{
    if (bytes == NULL || avail < 16 || std::memcmp(bytes, kScanMapsMagic, 4) != 0) {
        return false;
    }
    const unsigned int version = read_le_u16(bytes + 4);
    if (version != kScanMapsVersion && version != kScanMapsVersionLegacy) {
        return false;
    }
    const unsigned int payload = read_le_u16(bytes + 6);
    const unsigned map2 = scan_map2_bytes(sim);
    const unsigned map4 = scan_map4_bytes(sim);
    const unsigned growth = scan_growth_bytes(sim);
    if (payload != scan_maps_payload(sim, version) || avail < 8 + (std::size_t)payload) {
        return false;
    }
    if (map2 != (unsigned)sizeof(sim->pendingLandValueMap) ||
        map4 != (unsigned)sizeof(sim->pendingTerrainMap) ||
        growth != (unsigned)sizeof(sim->pendingRateOfGrowth) ||
        (version >= 2 && scan_power_bytes(sim) != (unsigned)sizeof(sim->pendingPowerGrid))) {
        return false;
    }
    sim->pendingCrimeAverage = (short)read_le_u16(bytes + 8);
    sim->pendingLandValueAverage = (short)read_le_u16(bytes + 10);
    sim->pendingPollutionAverage = (short)read_le_u16(bytes + 12);
    const unsigned char *in = bytes + 16;
    std::memcpy(sim->pendingLandValueMap, in, map2); in += map2;
    std::memcpy(sim->pendingPollutionMap, in, map2); in += map2;
    std::memcpy(sim->pendingCrimeMap, in, map2); in += map2;
    std::memcpy(sim->pendingTerrainMap, in, map4); in += map4;
    sim->pendingScanMapsValid = true;
    sim->pendingTrafficMapsValid = false;
    if (version >= 2) {
        std::memcpy(sim->pendingTrafficMap, in, map2); in += map2;
        std::memcpy(sim->pendingPopDensityMap, in, map2); in += map2;
        std::memcpy(sim->pendingRateOfGrowth, in, growth); in += growth;
        std::memcpy(sim->pendingPowerGrid, in, scan_power_bytes(sim));
        sim->pendingTrafficMapsValid = true;
    }
    return true;
}

// Trains, ships, planes, helicopters, monsters, tornados, explosions and
// buses as they stood at save time. Magic "LCP1", after LCS1 and before
// LCV1. Little-endian:
//   char magic[4] = { 'L','C','P','1' }
//   uint16 version = 1
//   uint16 payload
//   uint16 count, uint16 reserved
//   count records, 26 int32 fields each (type through speed, then
//   is_global as 0 or 1, then a reserved 0).
// A file without it (older saves) loads with an empty sprite list, as
// before. The reserved header word holds spriteCycle so movement stays
// in phase even when no sprite is on the map. Older builds skip
// the chunk: they read LCS1 by its payload length and still find LCV1
// at the end of the file.
static const char kSpritesMagic[4] = {'L', 'C', 'P', '1'};
static const unsigned int kSpritesVersion = 1;
static const unsigned int kSpritesFields = 26;
static const unsigned int kSpritesRecordBytes = kSpritesFields * 4;
static const unsigned int kSpritesMaxCount = 1024;

static unsigned sprites_payload(unsigned count)
{
    return 4u + count * kSpritesRecordBytes;
}

static std::size_t sprites_span(const unsigned char *bytes, std::size_t avail)
{
    if (bytes == NULL || avail < 8 || std::memcmp(bytes, kSpritesMagic, 4) != 0) {
        return 0;
    }
    const std::size_t span = 8 + (std::size_t)read_le_u16(bytes + 6);
    return span <= avail ? span : 0;
}

static std::size_t scan_maps_span(const unsigned char *bytes, std::size_t avail)
{
    if (bytes == NULL || avail < 8 || std::memcmp(bytes, kScanMapsMagic, 4) != 0) {
        return 0;
    }
    const std::size_t span = 8 + (std::size_t)read_le_u16(bytes + 6);
    return span <= avail ? span : 0;
}

static bool write_sprites(FILE *f, const Micropolis *sim)
{
    std::vector<SavedSprite> list;
    sim->collectSpritesForSave(list);
    if (list.size() > kSpritesMaxCount) {
        list.resize(kSpritesMaxCount);
    }
    const unsigned count = (unsigned)list.size();
    const unsigned payload = sprites_payload(count);
    std::vector<unsigned char> bytes(8 + payload);
    for (int i = 0; i < 4; ++i) {
        bytes[i] = (unsigned char)kSpritesMagic[i];
    }
    write_le_u16(bytes.data() + 4, kSpritesVersion);
    write_le_u16(bytes.data() + 6, payload);
    write_le_u16(bytes.data() + 8, count);
    write_le_u16(bytes.data() + 10, (unsigned short)sim->spriteCycleValue());
    unsigned char *out = bytes.data() + 12;
    for (const SavedSprite &rec : list) {
        const int fields[kSpritesFields] = {
            rec.type, rec.frame, rec.x, rec.y, rec.width, rec.height,
            rec.xOffset, rec.yOffset, rec.xHot, rec.yHot, rec.origX, rec.origY,
            rec.destX, rec.destY, rec.count, rec.soundCount, rec.dir, rec.newDir,
            rec.step, rec.flag, rec.control, rec.turn, rec.accel, rec.speed,
            rec.is_global ? 1 : 0, 0,
        };
        for (unsigned i = 0; i < kSpritesFields; ++i) {
            write_le_i32(out + i * 4, fields[i]);
        }
        out += kSpritesRecordBytes;
    }
    return fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
}

static bool read_sprites(Micropolis *sim, const unsigned char *bytes, std::size_t avail)
{
    sim->pendingSpritesValid = false;
    sim->pendingSprites.clear();
    const std::size_t span = sprites_span(bytes, avail);
    if (span == 0) {
        return false;
    }
    const unsigned int version = read_le_u16(bytes + 4);
    if (version != kSpritesVersion) {
        return false;
    }
    const unsigned int payload = read_le_u16(bytes + 6);
    if (span < 12 || payload != (unsigned)(span - 8)) {
        return false;
    }
    const unsigned count = read_le_u16(bytes + 8);
    if (count > kSpritesMaxCount || payload != sprites_payload(count)) {
        return false;
    }
    sim->pendingSpriteCycle = (short)read_le_u16(bytes + 10);
    const unsigned char *in = bytes + 12;
    sim->pendingSprites.reserve(count);
    for (unsigned i = 0; i < count; ++i) {
        int fields[kSpritesFields];
        for (unsigned f = 0; f < kSpritesFields; ++f) {
            fields[f] = read_le_i32(in + f * 4);
        }
        in += kSpritesRecordBytes;
        if (fields[0] <= SPRITE_NOTUSED || fields[0] >= SPRITE_COUNT) {
            continue;
        }
        SavedSprite rec;
        rec.type = fields[0];
        rec.frame = fields[1];
        rec.x = fields[2];
        rec.y = fields[3];
        rec.width = fields[4];
        rec.height = fields[5];
        rec.xOffset = fields[6];
        rec.yOffset = fields[7];
        rec.xHot = fields[8];
        rec.yHot = fields[9];
        rec.origX = fields[10];
        rec.origY = fields[11];
        rec.destX = fields[12];
        rec.destY = fields[13];
        rec.count = fields[14];
        rec.soundCount = fields[15];
        rec.dir = fields[16];
        rec.newDir = fields[17];
        rec.step = fields[18];
        rec.flag = fields[19];
        rec.control = fields[20];
        rec.turn = fields[21];
        rec.accel = fields[22];
        rec.speed = fields[23];
        rec.is_global = fields[24] != 0;
        sim->pendingSprites.push_back(rec);
    }
    sim->pendingSpritesValid = true;
    return true;
}

// Save-format marker (C1), always the last 12 bytes of a City 2 save:
// "LCV1", u16 format version, u16 flags, u16 original corner tile, u16 0.
// Format 1 is every save before the marker; format 2 adds the Data Center
// and micro nuclear tiles (873-875), which builds before them misread as
// tiny explosions. A build that finds a newer format refuses the file.
//
// Builds before the marker cannot read it, so a save that holds those
// tiles also swaps the corner tile map[0][0] for kCityFormatGuardTile, a
// value every older City 2 build rejects as "unknown tile". They refuse the
// file instead of silently breaking the city; this build puts the corner
// back from the marker. Flag bit 0 says the swap was made.
static const char kCityFormatMagic[4] = {'L', 'C', 'V', '1'};
static const unsigned int kCityFormatBytes = 12;
static const unsigned int kCityFormatGuardFlag = 1u;

static bool city_needs_format_guard(const Micropolis *sim)
{
    for (int x = 0; x < WORLD_W; ++x) {
        for (int y = 0; y < WORLD_H; ++y) {
            const unsigned int tile = sim->map[x][y] & LOMASK;
            if (tile == SPECIAL_DATACENTER_LOT || tile == SPECIAL_MICRONUKE || tile == SPECIAL_DATACENTER) {
                return true;
            }
        }
    }
    return false;
}

static bool write_city_format(FILE *f, bool guard, unsigned short corner)
{
    unsigned char chunk[kCityFormatBytes];
    for (int i = 0; i < 4; ++i) {
        chunk[i] = (unsigned char)kCityFormatMagic[i];
    }
    write_le_u16(chunk + 4, (unsigned int)Micropolis::kCityFormatVersion);
    write_le_u16(chunk + 6, guard ? kCityFormatGuardFlag : 0u);
    write_le_u16(chunk + 8, guard ? corner : 0u);
    write_le_u16(chunk + 10, 0);
    return fwrite(chunk, 1, kCityFormatBytes, f) == kCityFormatBytes;
}

bool Micropolis::readCityFormat(const unsigned char *bytes, std::size_t size, unsigned int &version,
                                unsigned int &flags, unsigned int &corner)
{
    version = 1;
    flags = 0;
    corner = 0;
    if (bytes == NULL || size < 27120 + kCityFormatBytes) {
        return false;
    }
    const unsigned char *chunk = bytes + size - kCityFormatBytes;
    if (std::memcmp(chunk, kCityFormatMagic, 4) != 0) {
        return false;
    }
    version = read_le_u16(chunk + 4);
    flags = read_le_u16(chunk + 6);
    corner = read_le_u16(chunk + 8);
    return true;
}

static void note_save_error(Micropolis *sim, int err, const char *fallback)
{
    sim->saveErrno = err;
    if (err != 0) {
        const char *text = std::strerror(err);
        sim->saveErrorDetail = text != NULL ? text : "Could not save the city";
    } else if (fallback != NULL && fallback[0] != '\0') {
        sim->saveErrorDetail = fallback;
    } else {
        sim->saveErrorDetail = "Could not save the city";
    }
}

/**
 * Load a city file from a given filename and (optionally) directory.
 * @param filename Name of the file to load.
 * @param dir      If not \c NULL, name of the directory containing the file.
 * @return Load was succesfull.
 */
bool Micropolis::loadCityFromMemory(const char *filename, const unsigned char *bytes, std::size_t size)
{
    preloadBytes = bytes;
    preloadSize = size;
    return loadCity(filename);
}

bool Micropolis::loadFileDir(const char *filename, const char *dir)
{
    std::vector<unsigned char> data;
    if (preloadBytes != nullptr) {
        const unsigned char *bytes = preloadBytes;
        const std::size_t size = preloadSize;
        preloadBytes = nullptr;
        preloadSize = 0;
        if (size > static_cast<std::size_t>(kMaxCityFileBytes)) {
            loadErrorDetail = "This file is too large to be a city save.";
            return false;
        }
        data.assign(bytes, bytes + size);
    } else {
        char *path = NULL;
        FILE *f;

        // If needed, construct a path to the file.
        if (dir != NULL) {
            path = (char *)malloc(strlen(dir) + 1 + strlen(filename) + 1);
            sprintf(path, "%s/%s", dir, filename);
            filename = path;
        }

        // Open the file.
        f = fopen(filename, "rb");

        // Before checking whether open() succeeded, first drop the path.
        if (path != NULL) {
            free(path);
        }

        // open() failed; report failure. The live city is left untouched.
        if (f == NULL) {
            return false;
        }

        // Read the whole file before writing into the live history or map.
        // A short or failed read used to leave a half-loaded city in place.
        bool too_large = false;
        const bool got = read_entire_file(f, data, too_large);
        fclose(f);
        if (too_large) {
            loadErrorDetail = "This file is too large to be a city save.";
            return false;
        }
        if (!got) {
            return false;
        }
    }
    loadErrorDetail.clear();
    if (data.size() < 27120) {
        return false;
    }

    const int histCount = HISTORY_LENGTH / (int)sizeof(short);
    const int miscCount = MISC_HISTORY_LENGTH / (int)sizeof(short);
    const int mapCount = WORLD_W * WORLD_H;
    std::vector<short> res(histCount);
    std::vector<short> com(histCount);
    std::vector<short> ind(histCount);
    std::vector<short> crime(histCount);
    std::vector<short> pollution(histCount);
    std::vector<short> money(histCount);
    std::vector<short> misc(miscCount);
    std::vector<short> tiles(mapCount);
    std::size_t off = 0;
    const bool parsed =
        take_shorts(data, off, res.data(), histCount) &&
        take_shorts(data, off, com.data(), histCount) &&
        take_shorts(data, off, ind.data(), histCount) &&
        take_shorts(data, off, crime.data(), histCount) &&
        take_shorts(data, off, pollution.data(), histCount) &&
        take_shorts(data, off, money.data(), histCount) &&
        take_shorts(data, off, misc.data(), miscCount) &&
        take_shorts(data, off, tiles.data(), mapCount);
    if (!parsed) {
        return false;
    }
    // C1: a newer save format is refused, not half-read. A guarded corner
    // tile goes back to the tile the city really has.
    std::size_t format_bytes = 0;
    {
        unsigned int version = 1;
        unsigned int flags = 0;
        unsigned int corner = 0;
        if (readCityFormat(data.data(), data.size(), version, flags, corner)) {
            format_bytes = kCityFormatBytes;
            if (version > (unsigned int)kCityFormatVersion) {
                loadErrorDetail = "This city was saved by a newer version of Lunduke City 2 (save format " +
                                  std::to_string(version) + "). Update the game to open it.";
                return false;
            }
            if ((flags & kCityFormatGuardFlag) != 0 && (unsigned short)tiles[0] == kCityFormatGuardTile) {
                tiles[0] = (short)corner;
            }
        }
    }
    // City files have no magic number, so check that the contents are
    // plausible before anything touches the live city.
    bool hasWideFunds = false;
    long long wideFundsRaw = 0;
    for (std::size_t i = 27120; i + 16 <= data.size(); i++) {
        if (std::memcmp(data.data() + i, kWideCityMagic, 4) == 0 && data[i + 4] == 1 &&
            data[i + 5] == 0 && (data[i + 6] & kWideFlagFunds) != 0) {
            hasWideFunds = true;
            wideFundsRaw = static_cast<long long>(read_le_i64(data.data() + i + 8));
            break;
        }
    }
    loadErrorDetail = checkCityContents(misc.data(), tiles.data(), mapCount, loadingSavedCity,
                                        hasWideFunds, data.size() == 27120, wideFundsRaw);
    if (!loadErrorDetail.empty()) {
        return false;
    }

    std::memcpy(resHist, res.data(), res.size() * sizeof(short));
    std::memcpy(comHist, com.data(), com.size() * sizeof(short));
    std::memcpy(indHist, ind.data(), ind.size() * sizeof(short));
    std::memcpy(crimeHist, crime.data(), crime.size() * sizeof(short));
    std::memcpy(pollutionHist, pollution.data(), pollution.size() * sizeof(short));
    std::memcpy(moneyHist, money.data(), money.size() * sizeof(short));
    std::memcpy(miscHist, misc.data(), misc.size() * sizeof(short));
    std::memcpy(&map[0][0], tiles.data(), tiles.size() * sizeof(short));
    marinaDock.clear();
    sanitizeLoadedZones();

    // 27120 is the classic payload. Newer saves append a city-name trailer,
    // then the cash-flow trailer, then the wide-value trailer.
    cityNameStored = false;
    cityNameStoredText.clear();
    clear_wide_city(this);
    std::size_t trailer = 27120;
    if (data.size() > 27120) {
        std::string stored;
        std::size_t used = 0;
        if (read_city_name_at(data.data() + 27120, data.size() - 27120, stored, &used)) {
            cityNameStored = true;
            cityNameStoredText = stored;
            trailer = 27120 + used;
        }
    }

    // Old files only have the capped history byte. A newer trailer, when
    // present, replaces that with the cash flow that was actually collected.
    seedCashFlowHistoryFromMoney();
    loadedExactCashFlow = false;
    if (data.size() > trailer &&
        read_cash_flow_history(this, data.data() + trailer, data.size() - trailer)) {
        trailer += cash_flow_trailer_bytes();
        loadedExactCashFlow = true;
    }
    std::size_t wide_bytes = 0;
    if (data.size() > trailer) {
        wide_bytes = wide_city_span(data.data() + trailer, data.size() - trailer);
        if (wide_bytes > 0) {
            read_wide_city(this, data.data() + trailer, data.size() - trailer);
        }
    }
    const std::size_t dock_at = trailer + wide_bytes;
    std::memset(&cityEvents, 0, sizeof(cityEvents));
    pendingScanMapsValid = false;
    pendingTrafficMapsValid = false;
    pendingSpritesValid = false;
    pendingSpriteCycle = 0;
    pendingSprites.clear();
    if (data.size() > dock_at + format_bytes) {
        const std::size_t avail = data.size() - dock_at - format_bytes;
        read_marina_dock(this, data.data() + dock_at, avail);
        const std::size_t dock_bytes = marina_dock_span(data.data() + dock_at, avail);
        std::size_t ev_bytes = 0;
        if (avail > dock_bytes) {
            ev_bytes = events_span(data.data() + dock_at + dock_bytes, avail - dock_bytes);
            if (ev_bytes > 0) {
                read_city_events(this, data.data() + dock_at + dock_bytes, ev_bytes);
            }
        }
        const std::size_t scan_at = dock_bytes + ev_bytes;
        std::size_t scan_bytes = 0;
        if (avail > scan_at) {
            scan_bytes = scan_maps_span(data.data() + dock_at + scan_at, avail - scan_at);
            if (scan_bytes > 0) {
                read_scan_maps(this, data.data() + dock_at + scan_at, avail - scan_at);
            }
        }
        const std::size_t spr_at = scan_at + scan_bytes;
        if (avail > spr_at) {
            read_sprites(this, data.data() + dock_at + spr_at, avail - spr_at);
        }
    }

    return true;
}

/**
 * Sanity-check the classic fields of a city file before loading it.
 * @param misc  miscHist as read from the file (host byte order).
 * @param tiles Map tiles as read from the file (host byte order).
 * @return Empty when plausible, otherwise a short reason for the user.
 */
std::string Micropolis::checkCityContents(const short *misc, const short *tiles, int tileCount,
                                          bool checkMisc, bool hasWideFunds, bool classicOnly,
                                          long long wideFundsRaw)
{
    // Scenario files carry no meaningful funds or date; loadScenario() sets them.
    if (checkMisc) {
        // Debt is allowed inside ±1e12. A wide trailer outside that range is
        // rejected with the raw 64-bit amount. Without a trailer, a classic
        // field below -1e9 is the same kind of damage.
        if (hasWideFunds && (wideFundsRaw > kWideMaxFunds || wideFundsRaw < -kWideMaxFunds)) {
            return "The city's funds are out of range (" + format_funds(wideFundsRaw) + ").";
        }
        const Quad funds = get_mac_long(misc + 50);
        if (!hasWideFunds && funds < -1000000000L) {
            return "The city's funds are out of range (" + format_funds(static_cast<long long>(funds)) + ").";
        }
        const Quad time = get_mac_long(misc + 8);
        const Quad kMaxTime = (Quad)(9999 - 1900) * 48;
        // The original Micropolis scenario files (exactly 27,120 bytes, no
        // trailers) store junk far past 9999 here; loadFile() clamps those as
        // before. Files written by Lunduke City always carry trailers, so
        // for them a date past 9999 means the file is damaged.
        if (time < 0 || (time > kMaxTime && !classicOnly)) {
            return "The city's date is out of range (after the year 9999 or before 1900).";
        }
    }
    int unknown = 0;
    int centres = 0;
    int badCentres = 0;
    for (int i = 0; i < tileCount; i++) {
        const unsigned short v = (unsigned short)tiles[i];
        const unsigned int t = v & LOMASK;
        const bool special_center = t == SPECIAL_ZOO || t == SPECIAL_PARK || t == SPECIAL_LIBRARY ||
                                    t == SPECIAL_PRISON || t == SPECIAL_MARINA || t == SPECIAL_FOUNTAIN ||
                                    t == SPECIAL_DATACENTER_LOT || t == SPECIAL_DATACENTER ||
                                    t == SPECIAL_MICRONUKE;
        const bool special = special_center || t == SPECIAL_BODY;
        if (t > CHURCH7LAST && !special) {
            unknown++;
        }
        if (v & ZONEBIT) {
            // A fountain or micro nuclear plant is one tile, so it does not
            // count toward the "every building is at least 3x3" centre budget.
            if (t != SPECIAL_FOUNTAIN && t != SPECIAL_MICRONUKE) {
                centres++;
            }
            if (t > CHURCH7LAST && !special_center) {
                badCentres++;
            }
        }
    }
    if (unknown > 0) {
        return "The map has " + std::to_string(unknown) + " unknown tile value" + (unknown == 1 ? "" : "s") + ".";
    }
    // Counted centres belong to buildings of at least 3x3, so a real map has
    // at most 1/9 of them. Fountains and micro plants are one tile and are not included.
    if (centres > tileCount / 9 || badCentres > 0) {
        return "The map has " + std::to_string(centres) + " building centres, more than can fit.";
    }
    return std::string();
}

/**
 * Clear ZONEBIT from loaded zone centres whose footprint leaves the map.
 * A damaged or crafted save can put a stadium, plant or any other zone
 * centre on the edge; the simulation then writes its footprint outside
 * the map array. Clearing the bit leaves the tile as inert scenery.
 * @return Number of zone centres cleared.
 */
int Micropolis::sanitizeLoadedZones()
{
    int cleared = 0;
    for (int x = 0; x < WORLD_W; x++) {
        for (int y = 0; y < WORLD_H; y++) {
            const MapValue v = map[x][y];
            if (!(v & ZONEBIT)) {
                continue;
            }
            const MapTile tile = v & LOMASK;
            int below = 1;  // tiles needed left/above the centre
            int above = 1;  // tiles needed right/below the centre
            if (tile == AIRPORT) {
                above = 4;
            } else if (tile == POWERPLANT || tile == NUCLEAR ||
                       tile == STADIUM || tile == FULLSTADIUM ||
                       tile == PORT || tile == SPECIAL_PRISON) {
                // Prison uses the stadium anchor: one tile up/left, two down/right.
                above = 2;
            } else if (tile == SPECIAL_FOUNTAIN || tile == SPECIAL_MICRONUKE) {
                below = 0;
                above = 0;
            }
            if (x - below < 0 || y - below < 0 ||
                x + above >= WORLD_W || y + above >= WORLD_H) {
                map[x][y] = v & ~ZONEBIT;
                cleared++;
            }
        }
    }
    return cleared;
}

/**
 * Load a file, and initialize the game variables.
 * @param filename Name of the file to load.
 * @return Load was succesfull.
 */
bool Micropolis::loadFile(const char *filename)
{
    long n;

    loadingSavedCity = true;
    const bool read = loadFileDir(filename, NULL);
    loadingSavedCity = false;
    if (!read) {
        return false;
    }

    /* total funds is a 32-bit value in two shorts at miscHist[50]. */
    n = get_mac_long(miscHist + 50);
    setFunds(n);

    /* cityTime shares that width. An 8-byte Quad also covered crimeRamp
       and pollutionRamp in miscHist[10] and miscHist[11]. */
    n = get_mac_long(miscHist + 8);
    cityTime = n;
    // The lasting disasters step when the city time moves on, not at once.
    cityEvents.lastStepTime = cityTime;

    setAutoBulldoze(miscHist[52] != 0);   // flag for autoBulldoze
    setAutoBudget(miscHist[53] != 0);     // flag for autoBudget
    setAutoGoto(miscHist[54] != 0);       // flag for auto-goto
    setEnableSound(miscHist[55] != 0);    // flag for the sound on/off
    setCityTax(miscHist[56]);
    setSpeed(miscHist[57]);
    changeCensus();
    mustUpdateOptions = true;

    /* yayaya */

    n = get_mac_long(miscHist + 58);
    policePercent = ((float)n) / ((float)65536);

    n = get_mac_long(miscHist + 60);
    firePercent = (float)n / (float)65536.0;

    n = get_mac_long(miscHist + 62);
    roadPercent = (float)n / (float)65536.0;

    cityTime = max((Quad)0, cityTime);
    // A corrupted save must not jump the calendar thousands of years ahead.
    // kMaxLoadedCityTime is year 9999 (48 cityTime units per year from 1900).
    {
        const Quad kMaxLoadedCityTime = (Quad)(9999 - 1900) * 48;
        if (cityTime > kMaxLoadedCityTime) {
            cityTime = kMaxLoadedCityTime;
        }
    }

    // If the tax is nonsensical, set it to a reasonable value.
    if (cityTax > 20 || cityTax < 0) {
        setCityTax(7);
    }

    // If the speed is nonsensical, set it to a reasonable value.
    if (simSpeed < 0 || simSpeed > 3) {
        setSpeed(3);
    }

    setSpeed(simSpeed);
    setPasses(1);

    // initFundingLevel() forces 100% and simLoadInit() maxes the service
    // effects. Keep the percents that were just read so the next tax year
    // bills them and the effects match.
    const float savedRoadPercent = roadPercent;
    const float savedPolicePercent = policePercent;
    const float savedFirePercent = firePercent;

    initFundingLevel();

    // doSimInit() runs a full mapScan that can grow or shrink zones,
    // and setValves() overwrites miscHist with valves computed from that
    // scan. Keep the tiles and the saved valves.
    std::vector<unsigned short> savedTiles((std::size_t)WORLD_W * (std::size_t)WORLD_H);
    for (int x = 0; x < WORLD_W; x++) {
        std::memcpy(&savedTiles[(std::size_t)x * WORLD_H], map[x], WORLD_H * sizeof(unsigned short));
    }
    const short savedResValve = miscHist[5];
    const short savedComValve = miscHist[6];
    const short savedIndValve = miscHist[7];
    const short savedCrimeRamp = miscHist[10];
    const short savedPollutionRamp = miscHist[11];

    // Set the scenario id to 0.
    initWillStuff();
    scenario = SC_NONE;
    initSimLoad = 1;
    doInitialEval = false;
    powerGridFresh = false; // the grid is still the previous city's
    doSimInit();

    for (int x = 0; x < WORLD_W; x++) {
        std::memcpy(map[x], &savedTiles[(std::size_t)x * WORLD_H], WORLD_H * sizeof(unsigned short));
    }
    // doSimInit() recomputed valves from a scan of the (mutated) map and
    // left doInitialEval set, which would run a second evaluation the
    // continued game would not have done. Put the saved valves back and
    // rebuild the power grid from the restored tiles.
    resValve = savedResValve;
    comValve = savedComValve;
    indValve = savedIndValve;
    miscHist[5] = savedResValve;
    miscHist[6] = savedComValve;
    miscHist[7] = savedIndValve;
    crimeRamp = savedCrimeRamp;
    pollutionRamp = savedPollutionRamp;
    doInitialEval = false;
    // A fresh power scan can disagree with the last periodic one. The
    // grid is restored from the LCS1 v2 trailer when the file has it.

    roadPercent = savedRoadPercent;
    policePercent = savedPolicePercent;
    firePercent = savedFirePercent;
    if (roadPercent < 0.0f) {
        roadPercent = 0.0f;
    } else if (roadPercent > 1.0f) {
        roadPercent = 1.0f;
    }
    if (policePercent < 0.0f) {
        policePercent = 0.0f;
    } else if (policePercent > 1.0f) {
        policePercent = 1.0f;
    }
    if (firePercent < 0.0f) {
        firePercent = 0.0f;
    } else if (firePercent > 1.0f) {
        firePercent = 1.0f;
    }
    roadEffect = (Quad)(roadPercent * (float)MAX_ROAD_EFFECT);
    policeEffect = (Quad)(policePercent * (float)MAX_POLICE_STATION_EFFECT);
    fireEffect = (Quad)(firePercent * (float)MAX_FIRE_STATION_EFFECT);

    // doSimInit's first land/crime pass cannot use last-period terrain and
    // pollution, so crime reads too high until the next scan. Put the saved
    // maps back (or settle them, on a file from before LCS1).
    applyOrSettleScanMapsAfterLoad();
    applyPendingSpritesAfterLoad();

    restoreEnableDisasters();
    invalidateMaps();

    // doSimInit scanned the map and cleared the January numbers. The wide
    // trailer, when the file has one, is the value that was saved. A file
    // without it keeps the classic treasury and the census the scan just
    // built from the map (the classic shorts are what simLoadInit read
    // when the trailer census is absent).
    if (wideFundsValid) {
        setFunds(wideFundsValue);
    }
    if (wideCensusValid) {
        resPop = wideResPop;
        comPop = wideComPop;
        indPop = wideIndPop;
        captureCensusSnapshot();
    }
    if (wideReceiptValid) {
        taxFund = wideTaxFund;
        roadFund = wideRoadFund;
        policeFund = widePoliceFund;
        fireFund = wideFireFund;
        taxReceiptKnown = true;
    } else {
        taxReceiptKnown = false;
    }
    // Review2 nov28 #2: not the last city's January flow. The front end
    // calls settleCashFlowAfterLoad() once it has put back the phase of
    // the 16-step cycle, which says whether this month's census is in.
    cashFlow = 0;

    return true;
}


void Micropolis::restoreEnableDisasters()
{
    const short code = miscHist[MISC_DISASTERS_SLOT];
    if (code == DISASTERS_FILE_OFF) {
        setEnableDisasters(false);
    } else {
        // 0 is every file written before the flag existed. 1 is on.
        // Any other leftover short in this unused slot stays on too, so a
        // classic scenario cannot turn disasters off by accident.
        setEnableDisasters(true);
    }
}


/**
 * Save a game to disk.
 * @param filename Name of the file to use for storing the game.
 * @return The game was saved successfully.
 */
// C-3 (round 15): a crash between mkostemp and rename leaves
// ".<base>.save-XXXXXX" next to the city. At the next save of the same name,
// remove such leftovers that are regular files owned by this user and have
// not been touched for a day. Other names and fresh temps are left alone.
static bool is_save_temp_name(const std::string &name, const std::string &base)
{
    const std::string prefix = "." + base + ".save-";
    if (name.size() != prefix.size() + 6 || name.compare(0, prefix.size(), prefix) != 0) {
        return false;
    }
    for (std::string::size_type i = prefix.size(); i < name.size(); ++i) {
        const char c = name[i];
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        if (!ok) {
            return false;
        }
    }
    return true;
}

int Micropolis::removeStaleSaveTemps(const std::string &dir, const std::string &base, long minAgeSeconds)
{
#ifdef _WIN32
    // No owner check on Windows: the folder's ACL already limits who can
    // create files there. Only plain files with the temp pattern go.
    const std::string open_dir = dir.empty() ? std::string(".\\") : dir;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(mp_widen(open_dir + "*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) {
        return 0;
    }
    int removed = 0;
    const time_t now = time(NULL);
    do {
        if ((fd.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != 0) {
            continue;
        }
        const int n = WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, NULL, 0, NULL, NULL);
        std::string name((size_t)(n > 1 ? n - 1 : 0), '\0');
        if (n > 1) {
            WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, &name[0], n, NULL, NULL);
        }
        if (!is_save_temp_name(name, base)) {
            continue;
        }
        struct _stat64 st;
        const std::string full = open_dir + name;
        if (mp_stat(full, &st) != 0 || (st.st_mode & _S_IFMT) != _S_IFREG) {
            continue;
        }
        if (now - st.st_mtime < minAgeSeconds) {
            continue;
        }
        if (mp_unlink(full) == 0) {
            ++removed;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return removed;
#else
    const std::string open_dir = dir.empty() ? std::string(".") : dir;
    const int dfd = open(open_dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dfd < 0) {
        return 0;
    }
    DIR *d = fdopendir(dfd);
    if (d == NULL) {
        close(dfd);
        return 0;
    }
    int removed = 0;
    const time_t now = time(NULL);
    while (struct dirent *ent = readdir(d)) {
        const std::string name = ent->d_name;
        if (!is_save_temp_name(name, base)) {
            continue;
        }
        struct stat st;
        if (fstatat(dfd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0 || !S_ISREG(st.st_mode) ||
            st.st_uid != geteuid()) {
            continue;
        }
        if (now - st.st_mtime < minAgeSeconds) {
            continue;
        }
        if (unlinkat(dfd, name.c_str(), 0) == 0) {
            ++removed;
        }
    }
    closedir(d);
    return removed;
#endif
}

bool Micropolis::saveFile(const char *requestedFilename, bool commitPending)
{
    saveErrno = 0;
    saveErrorDetail.clear();

    auto fail = [this](int err, const char *fallback) -> bool {
        note_save_error(this, err, fallback);
        return false;
    };

    if (requestedFilename == NULL || requestedFilename[0] == '\0') {
        return fail(EINVAL, "No file name");
    }

#ifdef _WIN32
    // Windows: no symlink following, owner or mode bits. Write a unique
    // temp file next to the target, flush it, and swap it in with
    // MoveFileEx(REPLACE_EXISTING | WRITE_THROUGH).
    const std::string fname(requestedFilename);
    struct _stat64 existing;
    if (mp_stat(fname, &existing) == 0) {
        if ((existing.st_mode & _S_IFMT) == _S_IFDIR) {
            return fail(EISDIR, nullptr);
        }
        if ((existing.st_mode & _S_IFMT) != _S_IFREG) {
            return fail(0, "Not a regular file");
        }
    } else if (errno != ENOENT) {
        return fail(errno, nullptr);
    }
    const std::string::size_type slash = fname.find_last_of("/\\");
    const std::string dir = (slash == std::string::npos) ? std::string() : fname.substr(0, slash + 1);
    const std::string base = (slash == std::string::npos) ? fname : fname.substr(slash + 1);
    removeStaleSaveTemps(dir, base, 24L * 60L * 60L);
    static const char kAlnum[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    std::random_device rd;
    std::string tmp;
    int fd = -1;
    for (int attempt = 0; attempt < 100 && fd < 0; ++attempt) {
        std::string suffix;
        for (int i = 0; i < 6; ++i) {
            suffix.push_back(kAlnum[rd() % (sizeof(kAlnum) - 1)]);
        }
        tmp = dir + "." + base + ".save-" + suffix;
        fd = _wopen(mp_widen(tmp).c_str(), _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY | _O_NOINHERIT,
                    _S_IREAD | _S_IWRITE);
        if (fd < 0 && errno != EEXIST) {
            return fail(errno, nullptr);
        }
    }
    if (fd < 0) {
        return fail(EEXIST, nullptr);
    }
#define unlink(p) mp_unlink(p)
#define fsync(f) _commit(f)
#else

    // C-2 (round 15): a city kept behind a symlink (~/Cities/main.cty ->
    // a synced or NAS file) is saved to the link's real file. The atomic
    // replace happens in the real file's folder, so the link stays a link.
    // A link whose target cannot be reached is refused with a Save As hint.
    std::string resolved(requestedFilename);
    struct stat existing;
    if (lstat(requestedFilename, &existing) == 0 && S_ISLNK(existing.st_mode)) {
        char *real = realpath(requestedFilename, NULL);
        if (real == NULL) {
            const int err = errno;
            std::string text = "The link points to a file that cannot be reached";
            const char *why = std::strerror(err);
            if (why != NULL && why[0] != '\0') {
                text += std::string(" (") + why + ")";
            }
            text += ". Use Save City As to choose another place";
            saveErrno = err;
            saveErrorDetail = text;
            return false;
        }
        resolved = real;
        std::free(real);
    }
    const char *filename = resolved.c_str();

    // Refuse anything that is not a real file. The final symlink was
    // resolved above, so a link here is one created in the meantime.
    if (lstat(filename, &existing) == 0) {
        if (S_ISLNK(existing.st_mode)) {
            return fail(0, "Is a symlink");
        }
        if (S_ISDIR(existing.st_mode)) {
            return fail(EISDIR, nullptr);
        }
        if (!S_ISREG(existing.st_mode)) {
            return fail(0, "Not a regular file");
        }
    } else if (errno != ENOENT) {
        return fail(errno, nullptr);
    }

    // C-2 (round 14): a unique temp name next to the target, created with
    // O_EXCL by mkstemp, so a user's own "<city>.tmp" is never touched.
    const bool had_existing = (lstat(filename, &existing) == 0);
    std::string fname(filename);
    const std::string::size_type slash = fname.rfind('/');
    const std::string dir = (slash == std::string::npos) ? std::string() : fname.substr(0, slash + 1);
    const std::string base = (slash == std::string::npos) ? fname : fname.substr(slash + 1);
    removeStaleSaveTemps(dir, base, 24L * 60L * 60L);
    std::string tmpl = dir + "." + base + ".save-XXXXXX";
    std::vector<char> tmpbuf(tmpl.begin(), tmpl.end());
    tmpbuf.push_back('\0');
    const int fd = mkostemp(tmpbuf.data(), O_CLOEXEC);
    if (fd < 0) {
        return fail(errno, nullptr);
    }
    const std::string tmp(tmpbuf.data());

    // C-1 (round 14): keep the original file's permissions; a new file
    // gets the usual 0666 minus the umask, like any other created file.
    mode_t want_mode;
    if (had_existing) {
        want_mode = existing.st_mode & 07777;
    } else {
        const mode_t mask = umask(0);
        umask(mask);
        want_mode = 0666 & ~mask;
    }
    // C-3 (round 15): best effort, like Paint. Keeps the file's group in a
    // shared folder; a user who may not take that owner or group still
    // saves, and the permission bits below are applied either way.
    if (had_existing) {
        if (fchown(fd, existing.st_uid, existing.st_gid) != 0) {
            if (fchown(fd, (uid_t)-1, existing.st_gid) != 0) {
                // Keep this process's owner and group.
            }
        }
    }
    if (fchmod(fd, want_mode) != 0) {
        const int err = errno;
        close(fd);
        unlink(tmp.c_str());
        return fail(err != 0 ? err : EIO, nullptr);
    }
#endif // _WIN32
    FILE *f = fdopen(fd, "wb");
    if (f == NULL) {
        const int err = errno;
        close(fd);
        unlink(tmp.c_str());
        return fail(err != 0 ? err : EIO, nullptr);
    }

    // The tax year is written into the temp file, but it is not taken from
    // the city until rename has put that file in place. A failed write
    // restores these header shorts and leaves the open year waiting.
    short misc_backup[MISC_HISTORY_LENGTH / 2];
    std::memcpy(misc_backup, miscHist, sizeof(misc_backup));

    const bool pending = budgetAwaitingAccept;
    const BudgetCharge charge = pending ? budgetCharge() : BudgetCharge();
    const Quad funds_for_file = pending ? (Quad)totalFunds + charge.posted : (Quad)totalFunds;
    const float road_for_file = pending ? charge.roadPercent : roadPercent;
    const float fire_for_file = pending ? charge.firePercent : firePercent;
    const float police_for_file = pending ? charge.policePercent : policePercent;

    /* total funds is a long.....    miscHist is array of ints */
    /* total funds is bien put in the 50th & 51th word of miscHist */
    /* find the address, cast the ptr to a longPtr, take contents */

    put_mac_long(miscHist + 50, funds_for_file);
    // The live census is wider than these shorts. Saturate so an old
    // reader sees the largest classic value, not a wrapped negative.
    miscHist[2] = saturateToShort(resPop);
    miscHist[3] = saturateToShort(comPop);
    miscHist[4] = saturateToShort(indPop);

    // Two shorts only. miscHist[10] and [11] are crimeRamp and pollutionRamp.
    put_mac_long(miscHist + 8, cityTime);

    miscHist[52] = autoBulldoze;   // flag for autoBulldoze
    miscHist[53] = autoBudget;     // flag for autoBudget
    miscHist[54] = autoGoto;       // flag for auto-goto
    miscHist[55] = enableSound;    // flag for the sound on/off
    miscHist[57] = simSpeed;
    miscHist[56] = cityTax;        /* post release */
    // Live difficulty. setValves is the only other writer, and a paused
    // or just-generated city may not have reached it yet.
    if (gameLevel >= LEVEL_FIRST && gameLevel <= LEVEL_LAST) {
        miscHist[15] = static_cast<short>(gameLevel);
    }
    miscHist[MISC_DISASTERS_SLOT] = enableDisasters ? DISASTERS_FILE_ON : DISASTERS_FILE_OFF;

    put_mac_long(miscHist + 58, (Quad)(int)(police_for_file * 65536));
    put_mac_long(miscHist + 60, (Quad)(int)(fire_for_file * 65536));
    put_mac_long(miscHist + 62, (Quad)(int)(road_for_file * 65536));

    // C-1 (round 11): a short fwrite leaves the reason in errno; keep it so
    // a full disk is reported as ENOSPC, not EIO.
    errno = 0;
    // C1: see kCityFormatMagic. The swap is for the file only.
    const bool format_guard = city_needs_format_guard(this);
    const unsigned short corner = map[0][0];
    if (format_guard) {
        map[0][0] = kCityFormatGuardTile;
    }
    const bool map_written =
        save_short(resHist, HISTORY_LENGTH / 2, f) &&
        save_short(comHist, HISTORY_LENGTH / 2, f) &&
        save_short(indHist, HISTORY_LENGTH / 2, f) &&
        save_short(crimeHist, HISTORY_LENGTH / 2, f) &&
        save_short(pollutionHist, HISTORY_LENGTH / 2, f) &&
        save_short(moneyHist, HISTORY_LENGTH / 2, f) &&
        save_short(miscHist, MISC_HISTORY_LENGTH / 2, f) &&
        save_short(((short *)&map[0][0]), WORLD_W * WORLD_H, f);
    map[0][0] = corner;
    bool result =
        map_written &&
        write_city_name(f, cityName) &&
        write_cash_flow_history(f, this) &&
        write_wide_city(f, this, funds_for_file) &&
        write_marina_dock(f, this) &&
        write_city_events(f, this) &&
        write_scan_maps(f, this) &&
        write_sprites(f, this) &&
        write_city_format(f, format_guard, corner);

    int ioerr = 0;
    if (!result) {
        ioerr = errno;
    }
    if (result && fflush(f) != 0) {
        result = false;
        ioerr = errno;
    }
    if (result && fsync(fd) != 0) {
        result = false;
        ioerr = errno;
    }
    if (fclose(f) != 0) {
        result = false;
        if (ioerr == 0) {
            ioerr = errno;
        }
    }
    if (!result) {
        std::memcpy(miscHist, misc_backup, sizeof(misc_backup));
        unlink(tmp.c_str());
        return fail(ioerr != 0 ? ioerr : EIO, nullptr);
    }
#ifdef _WIN32
    if (!MoveFileExW(mp_widen(tmp).c_str(), mp_widen(fname).c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const DWORD werr = GetLastError();
        errno = (werr == ERROR_ACCESS_DENIED || werr == ERROR_SHARING_VIOLATION) ? EACCES : EIO;
#else
    if (rename(tmp.c_str(), filename) != 0) {
#endif
        const int err = errno;
        std::memcpy(miscHist, misc_backup, sizeof(misc_backup));
        unlink(tmp.c_str());
        return fail(err != 0 ? err : EIO, nullptr);
    }

    // The new file is the city on disk. Collect the year that was written.
    // An autosave (commitPending false) leaves the year waiting in the live
    // city, so the budget window still opens as it would have.
    if (pending && !commitPending) {
        std::memcpy(miscHist, misc_backup, sizeof(misc_backup));
    }
    if (pending && commitPending) {
        commitBudgetPayment();
    }
    saveErrno = 0;
    saveErrorDetail.clear();
    return true;
}
#ifdef _WIN32
#undef unlink
#undef fsync
#endif


/**
 * Load a scenario.
 * @param s Scenario to load.
 * @note \a s cannot be \c SC_NONE.
 */
Quad Micropolis::scenarioStartCityTime(Scenario s)
{
    switch (s) {
        case SC_DULLSVILLE:
            return ((1900 - 1900) * 48) + 2;
        case SC_SAN_FRANCISCO:
            return ((1906 - 1900) * 48) + 2;
        case SC_HAMBURG:
            return ((1944 - 1900) * 48) + 2;
        case SC_BERN:
            return ((1965 - 1900) * 48) + 2;
        case SC_TOKYO:
            return ((1957 - 1900) * 48) + 2;
        case SC_DETROIT:
            return ((1972 - 1900) * 48) + 2;
        case SC_BOSTON:
            return ((2010 - 1900) * 48) + 2;
        case SC_RIO:
            return ((2047 - 1900) * 48) + 2;
        case SC_SEATTLE:
            // Late May 2020; the Autonomous Zone forms in June.
            return ((2020 - 1900) * 48) + 4 * 4 + 3;
        case SC_SAN_FRANCISCO_1962:
            // Start of May 1962; the escape is in June.
            return ((1962 - 1900) * 48) + 4 * 4;
        case SC_PORTLAND:
            // Mid-July 2020; the riot is in August.
            return ((2020 - 1900) * 48) + 6 * 4 + 2;
        case SC_SAN_DIEGO:
            // Start of March 2025; the lion gets out in April.
            return ((2025 - 1900) * 48) + 2 * 4;
        case SC_LEARN_TO_PLAY:
            // January 1900, same opening offset as Dullsville.
            return ((1900 - 1900) * 48) + 2;
        default:
            return 0;
    }
}

bool Micropolis::loadScenario(Scenario s)
{
    const char *name = NULL;
    const char *fname = NULL;
    Scenario which = SC_DULLSVILLE;
    Quad time = 0;
    int funds = 5000;

    if (s < SC_DULLSVILLE || s >= SC_COUNT) {
        s = SC_DULLSVILLE;
    }

    switch (s) {
        case SC_DULLSVILLE:
            name = "Dullsville";
            fname = "snro.111";
            which = SC_DULLSVILLE;
            funds = 5000;
            break;
        case SC_SAN_FRANCISCO:
            name = "San Francisco";
            fname = "snro.222";
            which = SC_SAN_FRANCISCO;
            funds = 20000;
            break;
        case SC_HAMBURG:
            name = "Hamburg";
            fname = "snro.333";
            which = SC_HAMBURG;
            funds = 20000;
            break;
        case SC_BERN:
            name = "Bern";
            fname = "snro.444";
            which = SC_BERN;
            funds = 20000;
            break;
        case SC_TOKYO:
            name = "Tokyo";
            fname = "snro.555";
            which = SC_TOKYO;
            funds = 20000;
            break;
        case SC_DETROIT:
            name = "Detroit";
            fname = "snro.666";
            which = SC_DETROIT;
            funds = 20000;
            break;
        case SC_BOSTON:
            name = "Boston";
            fname = "snro.777";
            which = SC_BOSTON;
            funds = 20000;
            break;
        case SC_RIO:
            name = "Rio de Janeiro";
            fname = "snro.888";
            which = SC_RIO;
            funds = 20000;
            break;
        case SC_SEATTLE:
            // Lunduke City 2's own map (data/scenarios/seattle.cty). It
            // opens in late May 2020; the Autonomous Zone forms in June.
            name = "Seattle";
            fname = "seattle.cty";
            which = SC_SEATTLE;
            funds = 20000;
            break;
        case SC_SAN_FRANCISCO_1962:
            // Lunduke City 2's own map (data/scenarios/sanfrancisco1962.cty).
            // It opens at the start of May 1962; the escape is in June.
            name = "San Francisco 1962";
            fname = "sanfrancisco1962.cty";
            which = SC_SAN_FRANCISCO_1962;
            funds = 20000;
            break;
        case SC_PORTLAND:
            // Lunduke City 2's own map (data/scenarios/portland.cty). It
            // opens in mid-July 2020; the riot is in August.
            name = "Portland";
            fname = "portland.cty";
            which = SC_PORTLAND;
            funds = 20000;
            break;
        case SC_SAN_DIEGO:
            // Lunduke City 2's own map (data/scenarios/sandiego.cty). It
            // opens at the start of March 2025; the lion gets out in April.
            name = "San Diego";
            fname = "sandiego.cty";
            which = SC_SAN_DIEGO;
            funds = 20000;
            break;
        case SC_LEARN_TO_PLAY:
            // Lunduke City 2 tutorial map (data/scenarios/brookside.cty).
            // The city is called Brookside; the picker name is Learn to Play.
            name = "Brookside";
            fname = "brookside.cty";
            which = SC_LEARN_TO_PLAY;
            funds = LEARN_TO_PLAY_FUNDS;
            break;
        default:
            NOT_REACHED();
            break;
    }

    // A failed read must not rename the city or run doSimInit on a partial map.
    if (!loadFileDir(fname, resourceDir.c_str())) {
        return false;
    }
    // A scenario is a fresh start. Mid-game sprites in a custom file must
    // not come back after doSimInit.
    pendingSpritesValid = false;
    pendingSpriteCycle = 0;
    pendingSprites.clear();

    cityFileName = "";
    setGameLevel(LEVEL_EASY);
    scenario = which;
    time = scenarioStartCityTime(which);
    cityTime = time;
    setFunds(funds);
    setCleanCityName(name);
    setSpeed(3);
    setCityTax(7);

    initWillStuff();
    initFundingLevel();
    updateFunds();
    invalidateMaps();
    // Review2 nov28 #2: a scenario starts with nothing collected, not with
    // the last city's January flow.
    cashFlow = 0;
    initSimLoad = 1;
    doInitialEval = false;
    powerGridFresh = false; // the grid is still the previous city's
    doSimInit();
    didLoadScenario();
    return true;
}


/** Report to the front-end that the scenario was loaded. */
void Micropolis::didLoadScenario()
{
    callback("didLoadScenario", "");
}

/**
 * Try to load a new game from disk.
 * @param filename Name of the file to load.
 * @return Game was loaded successfully.
 * @todo In what state is the game left when loading fails?
 * @todo String normalization code is duplicated in Micropolis::saveCityAs().
 *       Extract to a sub-function.
 * @bug Function fails if \c lastDot<lastSlash (ie with \c "x.y/bla" )
 */
bool Micropolis::loadCity(const char *filename)
{
    if (loadFile(filename)) {

        cityFileName = filename;

#ifdef _WIN32
        // A native dialog path uses backslashes. On POSIX a backslash is a
        // legal file-name character, so only Windows splits on it.
        const std::string::size_type lastSlash = cityFileName.find_last_of("/\\");
#else
        const std::string::size_type lastSlash = cityFileName.find_last_of('/');
#endif
        const std::string::size_type pos = (lastSlash == std::string::npos) ? 0 : lastSlash + 1;

        const std::string::size_type lastDot = cityFileName.find_last_of('.');
        const std::string::size_type last =
            (lastDot == std::string::npos || lastDot < pos) ? cityFileName.length() : lastDot;

        // Old saves have no name field. The filename stem is the fallback.
        // Newer saves store the real name, spaces included, and must not
        // be run through setCityName() (that turns non-alphanumerics into '_').
        const std::string newCityName = cityFileName.substr(pos, last - pos);
        if (!cityNameStored || !setCleanCityName(cityNameStoredText)) {
            setCleanCityName(newCityName);
        }

        didLoadCity();

        return true;

    } else {

        didntLoadCity((filename && *filename) ? filename : "(null)");

        return false;

    }
}

/** Report to the frontend that the game was successfully loaded. */
void Micropolis::didLoadCity()
{
    callback("didLoadCity", "");
}


/**
 * Report to the frontend that the game failed to load.
 * @param msg File that attempted to load
 */
void Micropolis::didntLoadCity(const char *msg)
{
    callback("didntLoadCity", "s", msg);
}


/**
 * Try to save the game.
 * @todo This is a no-op if the Micropolis::cityFileName is empty.
 *       In that case, we should probably warn the user about the failure.
 */
void Micropolis::saveCity()
{
    if (cityFileName.length() > 0) {

        doSaveCityAs();

    } else {
        if (saveFile(cityFileName.c_str())) {

            didSaveCity();

        } else {

            didntSaveCity(cityFileName.c_str());

        }
    }
}


/** Report to the frontend that the city is being saved. */
void Micropolis::doSaveCityAs()
{
    callback("saveCityAs", "");
}


/** Report to the frontend that the city was saved successfully. */
void Micropolis::didSaveCity()
{
    callback("didSaveCity", "");
}


/**
 * Report to the frontend that the city could not be saved.
 * @param msg Name of the file used
 */
void Micropolis::didntSaveCity(const char *msg)
{
    callback("didntSaveCity", "s", msg);
}


/**
 * Save the city under a new name (?)
 * @param filename Name of the file to use for storing the game.
 * @todo String normalization code is duplicated in Micropolis::loadCity().
 *       Extract to a sub-function.
 * @bug Function fails if \c lastDot<lastSlash (ie with \c "x.y/bla" )
 */
bool Micropolis::saveCityAs(const char *filename)
{
    // Keep the previous engine path when the write fails. The UI save
    // path stays put as well, and the old file is not truncated.
    if (saveFile(filename)) {

        cityFileName = filename;

        // The file stem is not the city name. Rename City, and names with
        // spaces, have to survive Save and Save As.
        didSaveCity();
        return true;

    }

    didntSaveCity((filename && *filename) ? filename : "(null)");
    return false;
}


////////////////////////////////////////////////////////////////////////
