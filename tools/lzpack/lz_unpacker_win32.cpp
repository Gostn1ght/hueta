// LostZoneUnpacker.exe — Standalone native Win32 GUI unpacker for Lost Zone (.db/.xdb) archives.
// Built alongside the engine in CI so it links src/xrCore/lzpack_archive.cpp with the
// CI-injected _lzpack_key.generated.h (and also opens plain X-Ray .db/.xdb archives).
// Zero external DLLs or Python required.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "lzpack_archive.h"

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

namespace fs = std::filesystem;

// ---- Minimal LZHuf decompressor (X-Ray DB chunk 0x80000001 header) ----
namespace lzhuf
{
constexpr int N = 4096, F = 60, THRESHOLD = 2, N_CHAR = 256 - THRESHOLD + F;
constexpr int T = N_CHAR * 2 - 1, R = T - 1, MAX_FREQ = 0x4000;

static const uint8_t d_len[256] = {
    0x03,0x03,0x03,0x03,0x03,0x03,0x03,0x03, 0x03,0x03,0x03,0x03,0x03,0x03,0x03,0x03,
    0x03,0x03,0x03,0x03,0x03,0x03,0x03,0x03, 0x03,0x03,0x03,0x03,0x03,0x03,0x03,0x03,
    0x04,0x04,0x04,0x04,0x04,0x04,0x04,0x04, 0x04,0x04,0x04,0x04,0x04,0x04,0x04,0x04,
    0x04,0x04,0x04,0x04,0x04,0x04,0x04,0x04, 0x04,0x04,0x04,0x04,0x04,0x04,0x04,0x04,
    0x04,0x04,0x04,0x04,0x04,0x04,0x04,0x04, 0x04,0x04,0x04,0x04,0x04,0x04,0x04,0x04,
    0x05,0x05,0x05,0x05,0x05,0x05,0x05,0x05, 0x05,0x05,0x05,0x05,0x05,0x05,0x05,0x05,
    0x05,0x05,0x05,0x05,0x05,0x05,0x05,0x05, 0x05,0x05,0x05,0x05,0x05,0x05,0x05,0x05,
    0x05,0x05,0x05,0x05,0x05,0x05,0x05,0x05, 0x05,0x05,0x05,0x05,0x05,0x05,0x05,0x05,
    0x05,0x05,0x05,0x05,0x05,0x05,0x05,0x05, 0x05,0x05,0x05,0x05,0x05,0x05,0x05,0x05,
    0x06,0x06,0x06,0x06,0x06,0x06,0x06,0x06, 0x06,0x06,0x06,0x06,0x06,0x06,0x06,0x06,
    0x06,0x06,0x06,0x06,0x06,0x06,0x06,0x06, 0x06,0x06,0x06,0x06,0x06,0x06,0x06,0x06,
    0x06,0x06,0x06,0x06,0x06,0x06,0x06,0x06, 0x06,0x06,0x06,0x06,0x06,0x06,0x06,0x06,
    0x07,0x07,0x07,0x07,0x07,0x07,0x07,0x07, 0x07,0x07,0x07,0x07,0x07,0x07,0x07,0x07,
    0x07,0x07,0x07,0x07,0x07,0x07,0x07,0x07, 0x07,0x07,0x07,0x07,0x07,0x07,0x07,0x07,
    0x07,0x07,0x07,0x07,0x07,0x07,0x07,0x07, 0x07,0x07,0x07,0x07,0x07,0x07,0x07,0x07,
    0x08,0x08,0x08,0x08,0x08,0x08,0x08,0x08, 0x08,0x08,0x08,0x08,0x08,0x08,0x08,0x08
};
static const uint8_t d_code[256] = {
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,
    0x02,0x02,0x02,0x02,0x02,0x02,0x02,0x02,0x02,0x02,0x02,0x02,0x02,0x02,0x02,0x02,
    0x03,0x03,0x03,0x03,0x03,0x03,0x03,0x03,0x03,0x03,0x03,0x03,0x03,0x03,0x03,0x03,
    0x04,0x04,0x04,0x04,0x04,0x04,0x04,0x04,0x05,0x05,0x05,0x05,0x05,0x05,0x05,0x05,
    0x06,0x06,0x06,0x06,0x06,0x06,0x06,0x06,0x07,0x07,0x07,0x07,0x07,0x07,0x07,0x07,
    0x08,0x08,0x08,0x08,0x08,0x08,0x08,0x08,0x09,0x09,0x09,0x09,0x09,0x09,0x09,0x09,
    0x0A,0x0A,0x0A,0x0A,0x0A,0x0A,0x0A,0x0A,0x0B,0x0B,0x0B,0x0B,0x0B,0x0B,0x0B,0x0B,
    0x0C,0x0C,0x0C,0x0C,0x0D,0x0D,0x0D,0x0D,0x0E,0x0E,0x0E,0x0E,0x0F,0x0F,0x0F,0x0F,
    0x10,0x10,0x10,0x10,0x11,0x11,0x11,0x11,0x12,0x12,0x12,0x12,0x13,0x13,0x13,0x13,
    0x14,0x14,0x14,0x14,0x15,0x15,0x15,0x15,0x16,0x16,0x16,0x16,0x17,0x17,0x17,0x17,
    0x18,0x18,0x19,0x19,0x1A,0x1A,0x1B,0x1B,0x1C,0x1C,0x1D,0x1D,0x1E,0x1E,0x1F,0x1F,
    0x20,0x20,0x21,0x21,0x22,0x22,0x23,0x23,0x24,0x24,0x25,0x25,0x26,0x26,0x27,0x27,
    0x28,0x28,0x29,0x29,0x2A,0x2A,0x2B,0x2B,0x2C,0x2C,0x2D,0x2D,0x2E,0x2E,0x2F,0x2F,
    0x30,0x31,0x32,0x33,0x34,0x35,0x36,0x37,0x38,0x39,0x3A,0x3B,0x3C,0x3D,0x3E,0x3F
};

std::vector<uint8_t> decompress(const uint8_t* src, size_t src_len)
{
    if (src_len < 4) throw std::runtime_error("Truncated LZHuf stream");
    uint32_t textsize = uint32_t(src[0]) | (uint32_t(src[1]) << 8) | (uint32_t(src[2]) << 16) | (uint32_t(src[3]) << 24);
    std::vector<uint8_t> out;
    out.reserve(textsize);
    if (!textsize) return out;

    size_t pos = 4;
    uint32_t getbuf = 0;
    int getlen = 0;
    auto getbit = [&]() -> int {
        while (getlen <= 8) {
            uint8_t b = (pos < src_len) ? src[pos++] : 0;
            getbuf |= uint32_t(b) << (8 - getlen);
            getlen += 8;
        }
        int bit = (getbuf & 0x8000) ? 1 : 0;
        getbuf = (getbuf << 1) & 0xFFFF;
        getlen--;
        return bit;
    };
    auto getbyte = [&]() -> int {
        while (getlen <= 8) {
            uint8_t b = (pos < src_len) ? src[pos++] : 0;
            getbuf |= uint32_t(b) << (8 - getlen);
            getlen += 8;
        }
        int val = (getbuf >> 8) & 0xFF;
        getbuf = (getbuf << 8) & 0xFFFF;
        getlen -= 8;
        return val;
    };

    uint16_t freq[T + 1]{};
    int prnt[T + N_CHAR]{};
    int son[T]{};
    for (int i = 0; i < N_CHAR; ++i) { freq[i] = 1; son[i] = i + T; prnt[i + T] = i; }
    for (int i = 0, j = N_CHAR; j <= R; i += 2, ++j) {
        freq[j] = freq[i] + freq[i + 1];
        son[j] = i;
        prnt[i] = prnt[i + 1] = j;
    }
    freq[T] = 0xFFFF;
    prnt[R] = 0;

    auto reconst = [&]() {
        int j = 0;
        for (int i = 0; i < T; ++i) {
            if (son[i] >= T) { freq[j] = (freq[i] + 1) / 2; son[j] = son[i]; ++j; }
        }
        for (int i = 0, k = N_CHAR; k < T; i += 2, ++k) {
            int l = i + 1;
            uint16_t f = freq[k] = freq[i] + freq[l];
            int m = k - 1;
            while (f < freq[m]) --m;
            ++m;
            std::memmove(&freq[m + 1], &freq[m], (k - m) * sizeof(uint16_t));
            freq[m] = f;
            std::memmove(&son[m + 1], &son[m], (k - m) * sizeof(int));
            son[m] = i;
        }
        for (int i = 0; i < T; ++i) {
            int k = son[i];
            if (k >= T) prnt[k] = i;
            else prnt[k] = prnt[k + 1] = i;
        }
    };
    auto update = [&](int c) {
        if (freq[R] == MAX_FREQ) reconst();
        c = prnt[c + T];
        do {
            uint16_t k = ++freq[c];
            int l = c + 1;
            if (k > freq[l]) {
                while (k > freq[++l]);
                --l;
                freq[c] = freq[l]; freq[l] = k;
                int i = son[c]; prnt[i] = l; if (i < T) prnt[i + 1] = l;
                int j = son[l]; son[l] = i; prnt[j] = c; if (j < T) prnt[j + 1] = c;
                son[c] = j;
                c = l;
            }
        } while ((c = prnt[c]) != 0);
    };

    uint8_t text_buf[N + F - 1];
    std::memset(text_buf, ' ', N - F);
    int r = N - F;
    while (out.size() < textsize) {
        int c = son[R];
        while (c < T) c = son[c + getbit()];
        c -= T;
        update(c);
        if (c < 256) {
            out.push_back(uint8_t(c));
            text_buf[r++] = uint8_t(c);
            r &= (N - 1);
        } else {
            int i = getbyte();
            int p_off = d_code[i] << 6;
            int j = d_len[i] - 2;
            while (j--) i = (i << 1) + getbit();
            int dist = p_off | (i & 0x3F);
            int start = (r - dist - 1) & (N - 1);
            int len = c - 255 + THRESHOLD;
            for (int k = 0; k < len && out.size() < textsize; ++k) {
                uint8_t b = text_buf[(start + k) & (N - 1)];
                out.push_back(b);
                text_buf[r++] = b;
                r &= (N - 1);
            }
        }
    }
    return out;
}
} // namespace lzhuf

// ---- Minimal LZO1X decompressor (X-Ray DB file entries) ----
namespace lzo1x
{
std::vector<uint8_t> decompress(const uint8_t* in, size_t in_len, size_t out_len)
{
    std::vector<uint8_t> out(out_len);
    const uint8_t* ip = in;
    const uint8_t* ip_end = in + in_len;
    uint8_t* op = out.data();
    uint8_t* op_end = op + out_len;
    uint32_t t = 0;

    auto ensure_in = [&](size_t n) { if (size_t(ip_end - ip) < n) throw std::runtime_error("LZO1X input underrun"); };
    auto ensure_out = [&](size_t n) { if (size_t(op_end - op) < n) throw std::runtime_error("LZO1X output overrun"); };

    ensure_in(1);
    if (*ip > 17) {
        t = *ip++ - 17;
        if (t < 4) goto match_next;
        ensure_in(t); ensure_out(t);
        do *op++ = *ip++; while (--t > 0);
        goto first_literal_run;
    }

    for (;;) {
        ensure_in(1);
        t = *ip++;
        if (t >= 16) goto match;
        if (t == 0) {
            while (ip < ip_end && *ip == 0) { t += 255; ip++; }
            ensure_in(1);
            t += 15 + *ip++;
        }
        t += 3;
        ensure_in(t); ensure_out(t);
        do *op++ = *ip++; while (--t > 0);

    first_literal_run:
        ensure_in(1);
        t = *ip++;
        if (t >= 16) goto match;
        ensure_in(1);
        {
            const uint8_t* m_pos = op - (1 + 0x0800) - (t >> 2) - (size_t(*ip++) << 2);
            if (m_pos < out.data()) throw std::runtime_error("LZO1X lookbehind underrun");
            ensure_out(3);
            *op++ = *m_pos++; *op++ = *m_pos++; *op++ = *m_pos++;
        }
        goto match_done;

        for (;;) {
        match:
            const uint8_t* m_pos = nullptr;
            if (t >= 64) {
                ensure_in(1);
                m_pos = op - 1 - ((t >> 2) & 7) - (size_t(*ip++) << 3);
                t = (t >> 5) - 1;
            } else if (t >= 32) {
                t &= 31;
                if (t == 0) {
                    while (ip < ip_end && *ip == 0) { t += 255; ip++; }
                    ensure_in(1);
                    t += 31 + *ip++;
                }
                ensure_in(2);
                m_pos = op - 1 - ((uint32_t(ip[0]) | (uint32_t(ip[1]) << 8)) >> 2);
                ip += 2;
            } else if (t >= 16) {
                m_pos = op - ((t & 8) << 11);
                t &= 7;
                if (t == 0) {
                    while (ip < ip_end && *ip == 0) { t += 255; ip++; }
                    ensure_in(1);
                    t += 7 + *ip++;
                }
                ensure_in(2);
                m_pos -= ((uint32_t(ip[0]) | (uint32_t(ip[1]) << 8)) >> 2);
                ip += 2;
                if (m_pos == op) goto eof_found;
                m_pos -= 0x4000;
            } else {
                ensure_in(1);
                m_pos = op - 1 - (t >> 2) - (size_t(*ip++) << 2);
                if (m_pos < out.data()) throw std::runtime_error("LZO1X lookbehind underrun");
                ensure_out(2);
                *op++ = *m_pos++; *op++ = *m_pos++;
                goto match_done;
            }
            if (m_pos < out.data()) throw std::runtime_error("LZO1X lookbehind underrun");
            t += 2;
            ensure_out(t);
            do *op++ = *m_pos++; while (--t > 0);

        match_done:
            t = ip[-2] & 3;
            if (t == 0) break;
        match_next:
            ensure_in(t); ensure_out(t);
            do *op++ = *ip++; while (--t > 0);
            ensure_in(1);
            t = *ip++;
        }
    }

eof_found:
    out.resize(size_t(op - out.data()));
    return out;
}
} // namespace lzo1x

// ---- Archive reader (supports both LZPACK1 and plain X-Ray .db/.xdb) ----
struct DbEntry
{
    std::string vpath;
    uint32_t offset = 0;
    uint32_t real_size = 0;
    uint32_t packed_size = 0;
};

class UniversalDbArchive
{
    HANDLE hFile_ = INVALID_HANDLE_VALUE;
    HANDLE hMap_ = nullptr;
    std::shared_ptr<LZPackArchive> lz_;
    uint32_t size_ = 0;
    bool protected_ = false;
public:
    std::vector<DbEntry> entries;

    explicit UniversalDbArchive(const fs::path& path)
    {
        hFile_ = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hFile_ == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot open file");
        LARGE_INTEGER li{};
        if (!GetFileSizeEx(hFile_, &li) || li.QuadPart <= 0 || li.QuadPart > 0xFFFFFFFFLL)
            throw std::runtime_error("Invalid file size");
        uint32_t phys = uint32_t(li.QuadPart);
        hMap_ = CreateFileMappingW(hFile_, nullptr, PAGE_READONLY, 0, 0, nullptr);
        if (!hMap_) throw std::runtime_error("CreateFileMapping failed");
        lz_ = LZPackArchive::open(hMap_, phys);
        if (lz_) {
            protected_ = true;
            size_ = lz_->length();
        } else {
            size_ = phys;
        }
        parse_toc(path.filename().string());
    }
    ~UniversalDbArchive()
    {
        lz_.reset();
        if (hMap_) CloseHandle(hMap_);
        if (hFile_ != INVALID_HANDLE_VALUE) CloseHandle(hFile_);
    }
    bool is_protected() const { return protected_; }

    void read_at(uint32_t offset, void* dst, uint32_t count) const
    {
        if (offset > size_ || count > size_ - offset) throw std::runtime_error("Read out of bounds");
        if (!count) return;
        if (lz_) { lz_->read(offset, dst, count); return; }
        LARGE_INTEGER li{}; li.QuadPart = offset;
        if (!SetFilePointerEx(hFile_, li, nullptr, FILE_BEGIN)) throw std::runtime_error("Seek failed");
        DWORD rd = 0;
        if (!ReadFile(hFile_, dst, count, &rd, nullptr) || rd != count) throw std::runtime_error("ReadFile failed");
    }

    void extract(const DbEntry& e, const fs::path& dst) const
    {
        fs::create_directories(dst.parent_path());
        std::ofstream out(dst, std::ios::binary | std::ios::trunc);
        if (!out) throw std::runtime_error("Cannot create output file");
        if (e.real_size != e.packed_size) {
            std::vector<uint8_t> packed(e.packed_size);
            read_at(e.offset, packed.data(), e.packed_size);
            auto plain = lzo1x::decompress(packed.data(), packed.size(), e.real_size);
            out.write(reinterpret_cast<const char*>(plain.data()), std::streamsize(plain.size()));
        } else {
            constexpr uint32_t CHUNK = 1024 * 1024;
            std::vector<uint8_t> buf((std::min)(CHUNK, e.real_size));
            uint32_t done = 0;
            while (done < e.real_size) {
                uint32_t take = (std::min)(CHUNK, e.real_size - done);
                read_at(e.offset + done, buf.data(), take);
                out.write(reinterpret_cast<const char*>(buf.data()), take);
                done += take;
            }
        }
    }

private:
    static std::string to_lower_slash(std::string s)
    {
        for (char& c : s) {
            if (c == '/') c = '\\';
            else if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
        }
        return s;
    }

    void parse_toc(const std::string& arc_name)
    {
        uint32_t pos = 0;
        std::vector<uint8_t> table;
        std::string entry_point = "$fs_root$";
        while (pos + 8 <= size_) {
            uint8_t hdr[8];
            read_at(pos, hdr, 8);
            pos += 8;
            uint32_t kind = lzpack::read32(hdr);
            uint32_t sz = lzpack::read32(hdr + 4);
            if (sz > size_ - pos) throw std::runtime_error("Corrupt chunk bounds in " + arc_name);
            uint32_t id = kind & 0x7FFFFFFFu;
            if (id == 1 || id == 666) {
                std::vector<uint8_t> raw(sz);
                read_at(pos, raw.data(), sz);
                if (kind & 0x80000000u) raw = lzhuf::decompress(raw.data(), raw.size());
                if (id == 1) table = std::move(raw);
                else {
                    std::string txt(reinterpret_cast<const char*>(raw.data()), raw.size());
                    std::istringstream iss(txt);
                    std::string line;
                    while (std::getline(iss, line)) {
                        auto eq = line.find('=');
                        if (eq != std::string::npos && line.substr(0, eq).find("entry_point") != std::string::npos) {
                            std::string val = line.substr(eq + 1);
                            while (!val.empty() && (val.front() == ' ' || val.front() == '\t')) val.erase(val.begin());
                            while (!val.empty() && (val.back() == ' ' || val.back() == '\t' || val.back() == '\r')) val.pop_back();
                            entry_point = val;
                        }
                    }
                }
            }
            pos += sz;
        }
        if (table.empty()) throw std::runtime_error("Missing TOC in " + arc_name);

        std::string ep = to_lower_slash(entry_point);
        while (!ep.empty() && ep.back() == '\\') ep.pop_back();
        if (ep == "$fs_root$") ep.clear();
        else if (ep.rfind("$fs_root$\\", 0) == 0) ep = ep.substr(10);
        else if (ep == "$game_data$") ep = "gamedata";
        else if (ep.rfind("$game_data$\\", 0) == 0) ep = "gamedata\\" + ep.substr(12);
        else if (ep == "$game_scripts$") ep = "gamedata\\scripts";
        else if (ep == "$game_config$") ep = "gamedata\\configs";

        size_t off = 0;
        while (off < table.size()) {
            if (off + 2 > table.size()) break;
            uint16_t rec_len = uint16_t(table[off]) | (uint16_t(table[off + 1]) << 8);
            off += 2;
            if (rec_len < 16 || off + rec_len > table.size()) break;
            uint32_t real = lzpack::read32(&table[off]);
            uint32_t packed = lzpack::read32(&table[off + 4]);
            std::string name(reinterpret_cast<const char*>(&table[off + 12]), rec_len - 16);
            uint32_t at = lzpack::read32(&table[off + rec_len - 4]);
            off += rec_len;
            name = to_lower_slash(name);
            if (!name.empty() && name.back() == '\\' && real == 0 && packed == 0) continue;
            if (name.find("..") != std::string::npos) continue;
            DbEntry e;
            e.vpath = ep.empty() ? name : (ep + "\\" + name);
            e.offset = at;
            e.real_size = real;
            e.packed_size = packed;
            entries.push_back(std::move(e));
        }
    }
};

// ---- Win32 GUI ----
enum {
    ID_EDIT_SRC = 101, ID_BTN_SRC_DIR = 102, ID_BTN_SRC_FILE = 103,
    ID_EDIT_DST = 104, ID_BTN_DST_DIR = 105,
    ID_EDIT_MASK = 106, ID_CHK_OVERWRITE = 107,
    ID_BTN_UNPACK = 108, ID_BTN_CANCEL = 109, ID_BTN_OPEN = 110,
    ID_PROGRESS = 111, ID_LOG = 112
};
constexpr UINT WM_APP_LOG = WM_APP + 1;
constexpr UINT WM_APP_PROGRESS = WM_APP + 2;
constexpr UINT WM_APP_DONE = WM_APP + 3;

static HWND g_hwnd = nullptr, g_src = nullptr, g_dst = nullptr, g_mask = nullptr;
static HWND g_chk = nullptr, g_btn_go = nullptr, g_btn_cancel = nullptr, g_prog = nullptr, g_log = nullptr;
static std::atomic<bool> g_running{false}, g_cancel{false};

static std::wstring cp1251_to_wide(const std::string& s)
{
    if (s.empty()) return {};
    int n = MultiByteToWideChar(1251, 0, s.c_str(), int(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(1251, 0, s.c_str(), int(s.size()), w.data(), n);
    return w;
}

static std::wstring utf8_to_wide(const std::string& s)
{
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), w.data(), n);
    return w;
}

static void post_log(const std::wstring& msg)
{
    auto* copy = new std::wstring(msg);
    PostMessageW(g_hwnd, WM_APP_LOG, 0, reinterpret_cast<LPARAM>(copy));
}

static std::wstring get_text(HWND h)
{
    int len = GetWindowTextLengthW(h);
    std::wstring s(len, L'\0');
    if (len > 0) GetWindowTextW(h, s.data(), len + 1);
    return s;
}

static std::wstring pick_folder(HWND owner, const wchar_t* title)
{
    BROWSEINFOW bi{};
    bi.hwndOwner = owner;
    bi.lpszTitle = title;
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return {};
    wchar_t buf[MAX_PATH]{};
    std::wstring res;
    if (SHGetPathFromIDListW(pidl, buf)) res = buf;
    CoTaskMemFree(pidl);
    return res;
}

static bool is_db_ext(const fs::path& p)
{
    std::wstring ext = p.extension().wstring();
    for (wchar_t& c : ext) c = towlower(c);
    return ext.rfind(L".db", 0) == 0 || ext.rfind(L".xdb", 0) == 0;
}

static void run_unpack(std::wstring src_str, std::wstring dst_str, std::wstring mask_str, bool overwrite)
{
    try {
        fs::path src(src_str), dst(dst_str);
        std::vector<fs::path> archives;
        if (fs::is_regular_file(src)) {
            archives.push_back(src);
        } else if (fs::is_directory(src)) {
            for (auto& it : fs::recursive_directory_iterator(src)) {
                if (it.is_regular_file() && is_db_ext(it.path())) archives.push_back(it.path());
            }
            std::sort(archives.begin(), archives.end());
        }
        if (archives.empty()) {
            post_log(L"[!] Архивы .db/.xdb не найдены.\r\n");
            PostMessageW(g_hwnd, WM_APP_DONE, 0, 0);
            return;
        }
        post_log(L"[*] Найдено архивов: " + std::to_wstring(archives.size()) + L"\r\n");
        size_t total_ok = 0, total_skip = 0, total_err = 0;
        for (size_t ai = 0; ai < archives.size() && !g_cancel; ++ai) {
            const auto& ap = archives[ai];
            try {
                UniversalDbArchive arc(ap);
                post_log(L"[+] " + ap.filename().wstring() + (arc.is_protected() ? L" [LZPACK1]" : L" [X-Ray DB]") +
                         L" — файлов: " + std::to_wstring(arc.entries.size()) + L"\r\n");
                for (size_t ei = 0; ei < arc.entries.size() && !g_cancel; ++ei) {
                    const auto& e = arc.entries[ei];
                    std::wstring wvpath = cp1251_to_wide(e.vpath);
                    if (!mask_str.empty() && mask_str != L"*" && !PathMatchSpecW(wvpath.c_str(), mask_str.c_str()))
                        continue;
                    fs::path out_p = dst / fs::path(wvpath);
                    if (!overwrite && fs::exists(out_p)) { ++total_skip; continue; }
                    arc.extract(e, out_p);
                    ++total_ok;
                }
            } catch (const std::exception& ex) {
                ++total_err;
                post_log(L"[!] Ошибка " + ap.filename().wstring() + L": " + utf8_to_wide(ex.what()) + L"\r\n");
            }
            int pct = int((ai + 1) * 100 / archives.size());
            PostMessageW(g_hwnd, WM_APP_PROGRESS, pct, 0);
        }
        post_log(L"[DONE] Распаковано: " + std::to_wstring(total_ok) +
                 L", пропущено: " + std::to_wstring(total_skip) +
                 L", ошибок: " + std::to_wstring(total_err) + L"\r\n");
    } catch (const std::exception& ex) {
        post_log(L"[FATAL] " + utf8_to_wide(ex.what()) + L"\r\n");
    }
    PostMessageW(g_hwnd, WM_APP_DONE, 0, 0);
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE: {
        HFONT hf = CreateFontW(16, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        auto mk = [&](const wchar_t* cls, const wchar_t* txt, DWORD st, int x, int y, int w, int h, int id) {
            HWND c = CreateWindowExW(0, cls, txt, WS_CHILD | WS_VISIBLE | st, x, y, w, h, hwnd, reinterpret_cast<HMENU>(intptr_t(id)), nullptr, nullptr);
            SendMessageW(c, WM_SETFONT, WPARAM(hf), TRUE);
            return c;
        };
        mk(L"STATIC", L"Источник (папка с .db/.xdb или файл):", 0, 16, 14, 300, 20, 0);
        g_src = mk(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, 16, 36, 510, 24, ID_EDIT_SRC);
        mk(L"BUTTON", L"Папка...", 0, 534, 35, 86, 26, ID_BTN_SRC_DIR);
        mk(L"BUTTON", L"Файл...", 0, 626, 35, 86, 26, ID_BTN_SRC_FILE);

        mk(L"STATIC", L"Папка назначения (куда распаковать):", 0, 16, 70, 300, 20, 0);
        g_dst = mk(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, 16, 92, 510, 24, ID_EDIT_DST);
        mk(L"BUTTON", L"Обзор...", 0, 534, 91, 86, 26, ID_BTN_DST_DIR);
        mk(L"BUTTON", L"Открыть", 0, 626, 91, 86, 26, ID_BTN_OPEN);

        mk(L"STATIC", L"Фильтр (например * или *.script):", 0, 16, 128, 220, 20, 0);
        g_mask = mk(L"EDIT", L"*", WS_BORDER | ES_AUTOHSCROLL, 240, 126, 200, 24, ID_EDIT_MASK);
        g_chk = mk(L"BUTTON", L"Перезаписывать файлы", BS_AUTOCHECKBOX, 460, 127, 220, 22, ID_CHK_OVERWRITE);
        SendMessageW(g_chk, BM_SETCHECK, BST_CHECKED, 0);

        g_btn_go = mk(L"BUTTON", L"Распаковать", BS_DEFPUSHBUTTON, 16, 164, 150, 30, ID_BTN_UNPACK);
        g_btn_cancel = mk(L"BUTTON", L"Отмена", WS_DISABLED, 176, 164, 110, 30, ID_BTN_CANCEL);
        g_prog = mk(PROGRESS_CLASSW, L"", PBS_SMOOTH, 298, 168, 414, 22, ID_PROGRESS);
        SendMessageW(g_prog, PBM_SETRANGE, 0, MAKELPARAM(0, 100));

        g_log = mk(L"EDIT", L"Lost Zone DB Unpacker готов (поддерживает LZPACK1 и обычные X-Ray .db/.xdb).\r\n",
                   WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL, 16, 206, 696, 280, ID_LOG);
        return 0;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp);
        if (id == ID_BTN_SRC_DIR) {
            auto p = pick_folder(hwnd, L"Выберите папку с архивами .db/.xdb");
            if (!p.empty()) SetWindowTextW(g_src, p.c_str());
        } else if (id == ID_BTN_SRC_FILE) {
            wchar_t buf[MAX_PATH]{};
            OPENFILENAMEW ofn{sizeof(ofn)};
            ofn.hwndOwner = hwnd;
            ofn.lpstrFilter = L"X-Ray Archives (*.db*;*.xdb*)\0*.db*;*.xdb*\0All Files (*.*)\0*.*\0";
            ofn.lpstrFile = buf;
            ofn.nMaxFile = MAX_PATH;
            ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
            if (GetOpenFileNameW(&ofn)) SetWindowTextW(g_src, buf);
        } else if (id == ID_BTN_DST_DIR) {
            auto p = pick_folder(hwnd, L"Выберите папку назначения");
            if (!p.empty()) SetWindowTextW(g_dst, p.c_str());
        } else if (id == ID_BTN_OPEN) {
            auto dst = get_text(g_dst);
            if (!dst.empty()) ShellExecuteW(hwnd, L"open", dst.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        } else if (id == ID_BTN_UNPACK && !g_running) {
            auto s = get_text(g_src), d = get_text(g_dst), m = get_text(g_mask);
            if (s.empty() || d.empty()) {
                MessageBoxW(hwnd, L"Укажите источник и папку назначения.", L"Lost Zone Unpacker", MB_ICONWARNING);
                return 0;
            }
            bool ov = SendMessageW(g_chk, BM_GETCHECK, 0, 0) == BST_CHECKED;
            g_running = true; g_cancel = false;
            EnableWindow(g_btn_go, FALSE); EnableWindow(g_btn_cancel, TRUE);
            SendMessageW(g_prog, PBM_SETPOS, 0, 0);
            std::thread(run_unpack, s, d, m, ov).detach();
        } else if (id == ID_BTN_CANCEL && g_running) {
            g_cancel = true;
            post_log(L"[*] Отмена...\r\n");
        }
        return 0;
    }
    case WM_APP_LOG: {
        std::unique_ptr<std::wstring> p(reinterpret_cast<std::wstring*>(lp));
        int len = GetWindowTextLengthW(g_log);
        SendMessageW(g_log, EM_SETSEL, len, len);
        SendMessageW(g_log, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(p->c_str()));
        return 0;
    }
    case WM_APP_PROGRESS:
        SendMessageW(g_prog, PBM_SETPOS, wp, 0);
        return 0;
    case WM_APP_DONE:
        g_running = false;
        EnableWindow(g_btn_go, TRUE); EnableWindow(g_btn_cancel, FALSE);
        return 0;
    case WM_DESTROY:
        g_cancel = true;
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int nShow)
{
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_PROGRESS_CLASS};
    InitCommonControlsEx(&icc);

    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"LostZoneUnpackerWnd";
    RegisterClassW(&wc);

    g_hwnd = CreateWindowExW(0, wc.lpszClassName, L"Lost Zone — DB Archive Unpacker",
                             WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                             CW_USEDEFAULT, CW_USEDEFAULT, 744, 540,
                             nullptr, nullptr, hInst, nullptr);
    ShowWindow(g_hwnd, nShow);
    UpdateWindow(g_hwnd);

    MSG m{};
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    CoUninitialize();
    return 0;
}
