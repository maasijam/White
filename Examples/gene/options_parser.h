// options_parser.h
// Parser for the Morphagene-compatible options.txt format:
//
//   name value //comment
//
// Lines that do not start with a letter (e.g. the "6 46345 0" header of a real
// Morphagene card), empty lines and "//" comments are ignored. Unknown options
// are ignored, so a card from a real Morphagene can be used as is.
#pragma once

#include <cstddef>
#include <cstdlib>
#include <cstring>

#include "morphagene_engine.h"

namespace mg
{
// Written to the card when no options.txt exists yet.
static const char kDefaultOptionsText[] =
    "//\r\n"
    "// Morphagene-style firmware options for DaisyWhite\r\n"
    "//\r\n"
    "// 0 option is default. Only change the number after the option name.\r\n"
    "// Ratios (mcr) accept -16.0 ... 16.0 (negative = gene plays in reverse).\r\n"
    "//\r\n"
    "vsop 0 //Varispeed option (not implemented in this firmware, ignored)\r\n"
    "inop 0 //Input option: 0 record SOS mix, 1 record input only\r\n"
    "pmin 0 //Phase modulation (not implemented in this firmware, ignored)\r\n"
    "omod 0 //Organize option: 0 organize at end of gene, 1 organize immediately\r\n"
    "gnsm 0 //Gene smooth: 0 classic, 1 smooth gene window\r\n"
    "rsop 0 //Record option: 0 record + splice = record new splice, record = record current splice; 1 swapped\r\n"
    "pmod 0 //Play option: 0 classic, 1 momentary, 2 trigger loop (toggle 1 on the panel overrides)\r\n"
    "ckop 0 //Clock option: 0 hybrid gene shift/time stretch, 1 gene shift only, 2 time stretch only (toggle 0 overrides)\r\n"
    "cvop 0 //CV out: 0 envelope follower on CV out 1, 1 gene ramp on CV out 1\r\n"
    "mcrm 0 //Morph chord mode: 0 fixed (2nd/3rd/4th gene = mcr1/mcr2/mcr3), 1 random (every gene picks one of mcr1..3)\r\n"
    "mcr1 2.00000 //Morph chord ratio of 2nd gene\r\n"
    "mcr2 3.00000 //Morph chord ratio of 3rd gene\r\n"
    "mcr3 4.00000 //Morph chord ratio of 4th gene\r\n"
    "//\r\n"
    "// mcr1..mcr3 detune the 2nd..4th gene of the overlapping stack when Morph is at its highest settings.\r\n"
    "// 1.00000 = unison, negative = that gene plays in reverse. Range 0.06250 (-4 octaves) to 16.00000 (+4 octaves).\r\n"
    "// 12-TET ratios (semitones up): 1 = 1.05946, 2 = 1.12246, 3 = 1.18921, 4 = 1.25992, 5 = 1.33484,\r\n"
    "// 6 = 1.41421, 7 = 1.49831, 8 = 1.58740, 9 = 1.68179, 10 = 1.78180, 11 = 1.88775, 12 = 2.00000 (octave).\r\n"
    "// Octave down = 0.50000, fifth down = 0.66742, 2 octaves up = 4.00000.\r\n";

namespace detail
{
inline bool isAlpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
inline bool isAlnum(char c) { return isAlpha(c) || (c >= '0' && c <= '9'); }
inline char lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

// assign integer option when value is within [0, maxv]
inline void setInt(uint8_t& dst, float v, int maxv)
{
    const int i = (int)(v + (v < 0.f ? -0.5f : 0.5f));
    if(i >= 0 && i <= maxv)
        dst = (uint8_t)i;
}
} // namespace detail

// Returns the number of recognised options (0 = nothing usable found).
inline int ParseOptions(const char* text, size_t len, Options& o)
{
    int    found = 0;
    size_t i     = 0;
    while(i < len && text[i])
    {
        // one line
        size_t end = i;
        while(end < len && text[end] && text[end] != '\n' && text[end] != '\r')
            end++;
        char line[160];
        size_t n = end - i;
        if(n >= sizeof(line))
            n = sizeof(line) - 1;
        std::memcpy(line, text + i, n);
        line[n] = 0;
        i       = end;
        while(i < len && (text[i] == '\n' || text[i] == '\r'))
            i++;

        // strip comment
        for(size_t k = 0; k + 1 < n; k++)
            if(line[k] == '/' && line[k + 1] == '/')
            {
                line[k] = 0;
                n       = k;
                break;
            }

        size_t p = 0;
        while(p < n && (line[p] == ' ' || line[p] == '\t'))
            p++;
        if(p >= n || !detail::isAlpha(line[p]))
            continue;

        char   key[12];
        size_t kl = 0;
        while(p < n && detail::isAlnum(line[p]) && kl < sizeof(key) - 1)
            key[kl++] = detail::lower(line[p++]);
        key[kl] = 0;
        if(p < n && detail::isAlnum(line[p]))
            continue; // key too long -> unknown

        while(p < n && (line[p] == ' ' || line[p] == '\t' || line[p] == '=' || line[p] == ':'))
            p++;
        if(p >= n)
            continue;
        char* endp = nullptr;
        const float v = std::strtof(line + p, &endp);
        if(endp == line + p)
            continue; // no number

        if(!std::strcmp(key, "inop")) { detail::setInt(o.inop, v, 1); found++; }
        else if(!std::strcmp(key, "omod")) { detail::setInt(o.omod, v, 1); found++; }
        else if(!std::strcmp(key, "gnsm")) { detail::setInt(o.gnsm, v, 1); found++; }
        else if(!std::strcmp(key, "rsop")) { detail::setInt(o.rsop, v, 1); found++; }
        else if(!std::strcmp(key, "pmod")) { detail::setInt(o.pmod, v, 2); found++; }
        else if(!std::strcmp(key, "ckop")) { detail::setInt(o.ckop, v, 2); found++; }
        else if(!std::strcmp(key, "cvop")) { detail::setInt(o.cvop, v, 1); found++; }
        else if(!std::strcmp(key, "mcrm")) { detail::setInt(o.mcrm, v, 1); found++; }
        else if(!std::strcmp(key, "vsop") || !std::strcmp(key, "pmin")) { found++; } // accepted, ignored
        else if(key[0] == 'm' && key[1] == 'c' && key[2] == 'r' && key[3] >= '1' && key[3] <= '3'
                && key[4] == 0)
        {
            const float a = v < 0.f ? -v : v;
            if(a >= 0.0625f && a <= 16.f)
                o.mcr[key[3] - '1'] = v;
            found++;
        }
    }
    return found;
}

} // namespace mg