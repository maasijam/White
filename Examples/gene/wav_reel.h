// wav_reel.h
// Reel <-> WAV file conversion, independent of the file system.
//
// Reel files are the same as on the Morphagene: 32-bit float, 48 kHz, stereo .wav
// with the splice markers stored as standard cue points.  Layout written by this
// code (so that parts of the file can be updated in place):
//
//   RIFF(12) | fmt (24) | data header (8) | audio ... | cue chunk (optional)
//
// Reading is more tolerant: mono / stereo, 16/24/32-bit PCM or 32-bit float,
// WAVE_FORMAT_EXTENSIBLE, any chunk order, extra chunks (LIST, smpl ...).
//
// The file class F must provide:
//   bool     Read(void* p, uint32_t n, uint32_t* got);
//   bool     Write(const void* p, uint32_t n);
//   bool     Seek(uint32_t pos);
//   uint32_t Size();
//   bool     Truncate();   // at the current position
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "morphagene_engine.h"

namespace mg
{
namespace wav
{
constexpr uint32_t kHeaderBytes = 44;
constexpr uint32_t kCueMaxBytes = 12 + 24 * (uint32_t)kMaxSplices;
typedef void (*Yield)();

inline void     put16(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
inline void     put32(uint8_t* p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}
inline uint32_t get16(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
inline uint32_t get32(const uint8_t* p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16)
           | ((uint32_t)p[3] << 24);
}
inline bool fcc(const uint8_t* p, const char* s) { return std::memcmp(p, s, 4) == 0; }

// number of cue points that are written for a splice table of n splices
inline uint32_t CuePoints(uint32_t n) { return n > 1 ? n - 1 : 0; }

inline void BuildHeader(uint8_t* h, uint32_t frames, uint32_t splices, uint32_t sr = 48000)
{
    const uint32_t dataBytes = frames * 8;
    const uint32_t cp        = CuePoints(splices);
    const uint32_t cueBytes  = cp ? 12 + 24 * cp : 0;
    std::memcpy(h, "RIFF", 4);
    put32(h + 4, 4 + 24 + 8 + dataBytes + cueBytes);
    std::memcpy(h + 8, "WAVEfmt ", 8);
    put32(h + 16, 16);
    put16(h + 20, 3); // IEEE float
    put16(h + 22, 2); // stereo
    put32(h + 24, sr);
    put32(h + 28, sr * 8);
    put16(h + 32, 8);
    put16(h + 34, 32);
    std::memcpy(h + 36, "data", 4);
    put32(h + 40, dataBytes);
}

// markers[0] is the implicit reel start and is not written. Returns bytes.
inline uint32_t BuildCue(uint8_t* o, const uint32_t* markers, uint32_t splices)
{
    const uint32_t cp = CuePoints(splices);
    if(!cp)
        return 0;
    std::memcpy(o, "cue ", 4);
    put32(o + 4, 4 + 24 * cp);
    put32(o + 8, cp);
    for(uint32_t i = 0; i < cp; i++)
    {
        uint8_t* p = o + 12 + 24 * i;
        put32(p, i + 1);          // id
        put32(p + 4, markers[i + 1]); // position
        std::memcpy(p + 8, "data", 4);
        put32(p + 12, 0);             // chunk start
        put32(p + 16, 0);             // block start
        put32(p + 20, markers[i + 1]); // sample offset
    }
    return 12 + 24 * cp;
}

template <class F>
bool writeFrames(F& f, const Frame* d, uint32_t from, uint32_t to, uint8_t* io, uint32_t iocap,
                 Yield y)
{
    const uint32_t per = iocap / 8;
    while(from < to)
    {
        const uint32_t n = (to - from) < per ? (to - from) : per;
        std::memcpy(io, d + from, (size_t)n * 8);
        if(!f.Write(io, n * 8))
            return false;
        from += n;
        if(y)
            y();
    }
    return true;
}

// Writes a complete new file.  io: bounce buffer (>= kCueMaxBytes, multiple of 8).
template <class F>
bool WriteFull(F& f, const Frame* d, uint32_t len, const uint32_t* markers, uint32_t splices,
               uint8_t* io, uint32_t iocap, Yield y = nullptr)
{
    if(iocap < kCueMaxBytes + 8)
        return false;
    uint8_t h[kHeaderBytes];
    BuildHeader(h, len, splices);
    if(!f.Write(h, kHeaderBytes))
        return false;
    if(!writeFrames(f, d, 0, len, io, iocap, y))
        return false;
    const uint32_t cb = BuildCue(io, markers, splices);
    return cb == 0 || f.Write(io, cb);
}

// Updates an existing file written by WriteFull (same layout) in place:
// audio frames [lo,hi) (hi may be <= lo for "markers only"), then cue chunk + header.
// The file must already contain at least min(lo, len) frames.
template <class F>
bool WritePartial(F& f, const Frame* d, uint32_t len, uint32_t lo, uint32_t hi,
                  const uint32_t* markers, uint32_t splices, uint8_t* io, uint32_t iocap,
                  Yield y = nullptr)
{
    if(iocap < kCueMaxBytes + 8)
        return false;
    if(hi > len)
        hi = len;
    if(hi > lo)
    {
        if(!f.Seek(kHeaderBytes + lo * 8))
            return false;
        if(!writeFrames(f, d, lo, hi, io, iocap, y))
            return false;
    }
    if(!f.Seek(kHeaderBytes + len * 8))
        return false;
    const uint32_t cb = BuildCue(io, markers, splices);
    if(cb && !f.Write(io, cb))
        return false;
    if(!f.Truncate())
        return false;
    uint8_t h[kHeaderBytes];
    BuildHeader(h, len, splices);
    return f.Seek(0) && f.Write(h, kHeaderBytes);
}

struct ReadResult
{
    uint32_t len        = 0;     // frames loaded
    uint32_t n_markers  = 0;     // splice markers (without the implicit 0)
    bool     native     = false; // file has exactly the layout WriteFull produces
};

// Loads a reel.  markers must have room for kMaxSplices entries.
template <class F>
bool ReadReel(F& f, Frame* d, uint32_t cap, uint32_t* markers, ReadResult& res, uint8_t* io,
              uint32_t iocap, Yield y = nullptr)
{
    res = ReadResult();
    if(iocap < 256)
        return false;
    const uint32_t fsize = f.Size();
    uint8_t        h[12];
    uint32_t       got = 0;
    if(!f.Seek(0) || !f.Read(h, 12, &got) || got != 12 || !fcc(h, "RIFF") || !fcc(h + 8, "WAVE"))
        return false;

    bool     haveFmt = false, haveData = false;
    uint32_t tag = 0, ch = 0, bits = 0, dataOff = 0, dataSize = 0;
    uint32_t cueN = 0;
    uint32_t cuePos[kMaxSplices];

    uint32_t pos = 12;
    while(pos + 8 <= fsize)
    {
        uint8_t ck[8];
        if(!f.Seek(pos) || !f.Read(ck, 8, &got) || got != 8)
            break;
        uint32_t size = get32(ck + 4);
        const uint32_t body = pos + 8;
        if(fcc(ck, "fmt "))
        {
            uint8_t b[40] = {0};
            const uint32_t n = size < 40 ? size : 40;
            if(!f.Read(b, n, &got) || got < 16)
                return false;
            tag  = get16(b);
            ch   = get16(b + 2);
            bits = get16(b + 14);
            if(tag == 0xFFFE && got >= 26)
                tag = get16(b + 24); // sub format
            haveFmt = true;
        }
        else if(fcc(ck, "data"))
        {
            dataOff  = body;
            dataSize = (size > fsize - body) ? fsize - body : size; // streamed / truncated
            haveData = true;
            if(size == 0xFFFFFFFFu)
                size = dataSize;
        }
        else if(fcc(ck, "cue ") && size >= 4)
        {
            uint8_t cn[4];
            if(f.Read(cn, 4, &got) && got == 4)
            {
                uint32_t cnt = get32(cn);
                for(uint32_t i = 0; i < cnt && (4 + 24 * (i + 1)) <= size; i++)
                {
                    uint8_t p[24];
                    if(!f.Read(p, 24, &got) || got != 24)
                        break;
                    uint32_t v = get32(p + 20); // sample offset
                    if(v == 0)
                        v = get32(p + 4);       // position
                    if(cueN < kMaxSplices)
                        cuePos[cueN++] = v;
                }
            }
        }
        const uint32_t next = body + size + (size & 1u);
        if(next <= pos) // overflow guard
            break;
        pos = next;
    }
    if(!haveFmt || !haveData || (ch != 1 && ch != 2))
        return false;
    const bool isFloat = tag == 3 && bits == 32;
    const bool isPcm   = tag == 1 && (bits == 16 || bits == 24 || bits == 32);
    if(!isFloat && !isPcm)
        return false;

    const uint32_t bps = bits / 8, bpf = bps * ch;
    uint32_t       frames = dataSize / bpf;
    const bool     trunc  = frames > cap;
    if(trunc)
        frames = cap;

    if(!f.Seek(dataOff))
        return false;
    const uint32_t per = iocap / bpf;
    uint32_t       done = 0;
    while(done < frames)
    {
        const uint32_t n = (frames - done) < per ? (frames - done) : per;
        if(!f.Read(io, n * bpf, &got) || got != n * bpf)
            return false;
        const uint8_t* p = io;
        for(uint32_t i = 0; i < n; i++)
        {
            float v[2];
            for(uint32_t c = 0; c < ch; c++)
            {
                if(isFloat)
                {
                    uint32_t u = get32(p);
                    std::memcpy(&v[c], &u, 4);
                }
                else if(bits == 16)
                    v[c] = (float)(int16_t)get16(p) * (1.f / 32768.f);
                else if(bits == 24)
                {
                    int32_t s = (int32_t)(((uint32_t)p[0] << 8) | ((uint32_t)p[1] << 16)
                                          | ((uint32_t)p[2] << 24));
                    v[c] = (float)(s >> 8) * (1.f / 8388608.f);
                }
                else
                    v[c] = (float)((double)(int32_t)get32(p) * (1.0 / 2147483648.0));
                p += bps;
            }
            d[done + i].l = v[0];
            d[done + i].r = ch == 2 ? v[1] : v[0];
        }
        done += n;
        if(y)
            y();
    }

    // markers: sorted, unique, inside the reel
    for(uint32_t i = 1; i < cueN; i++) // insertion sort
    {
        const uint32_t v = cuePos[i];
        uint32_t       j = i;
        while(j > 0 && cuePos[j - 1] > v)
        {
            cuePos[j] = cuePos[j - 1];
            j--;
        }
        cuePos[j] = v;
    }
    uint32_t m = 0;
    for(uint32_t i = 0; i < cueN; i++)
        if(cuePos[i] >= 16 && cuePos[i] + 16 <= frames && (m == 0 || cuePos[i] >= markers[m - 1] + 16))
            markers[m++] = cuePos[i];

    res.len       = frames;
    res.n_markers = m;
    res.native    = isFloat && ch == 2 && dataOff == kHeaderBytes && !trunc;
    return true;
}

} // namespace wav
} // namespace mg