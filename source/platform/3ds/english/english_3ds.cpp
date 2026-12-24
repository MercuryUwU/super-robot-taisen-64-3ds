// Super Robot Taisen 64 in English, for the 3DS. The game loads and keeps its
// Japanese text as ever; only what is drawn changes. Around the two passes of
// the game's text engine (8008DC40, 8008EB5C) every label and dialogue body
// that has a translation is left out of the original's drawing, and its English
// is drawn in the same place: each line is one CI4 strip, rasterised here from
// a pixel font into spare RDRAM, and one texture rectangle.
// Nothing the game reads is changed, so saves and save states are unaffected
// and a text without a translation stays Japanese.
// Data: english.bin (tools/build_english.py), linked in by english_data.S.
// With a file sdmc:/3ds/SRW64/JAPANESE.TXT the game is the original.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#include "recomp.h"

extern "C" const uint8_t srw64_english_data[], srw64_english_data_end[];
extern "C" void srw64_original_text_back(uint8_t* rdram, recomp_context* ctx);    // 8008DC40
extern "C" void srw64_original_text_front(uint8_t* rdram, recomp_context* ctx);   // 8008EB5C
extern "C" void srw64_original_label_load(uint8_t* rdram, recomp_context* ctx);   // 8008CF14

namespace {

// ---- the text engine's pools, and spare memory between the N64's 8 MB and the recomp heap (0xA00000)
constexpr uint32_t kLabels = 0x15CB00, kLabelSize = 0x34, kLabelCount = 60;
constexpr uint32_t kBodies = 0xFBAB0, kBodySize = 0x218, kBodyCount = 2;
constexpr uint32_t kHandles = 0x160340, kPalettes = 0x178B52, kFontHandle = 0x160308;
constexpr uint32_t kStrips = 0x900000, kStripSize = 2048, kStripCount = 224, kStripKey = 2040;
constexpr int kStripRows = 14, kStripMax = 288, kBaseline = 11;   // rows above the baseline in a strip

uint8_t rd8(const uint8_t* m, uint32_t a) { return m[(a & 0xFFFFFF) ^ 3]; }
uint16_t rd16(const uint8_t* m, uint32_t a) { uint16_t v; memcpy(&v, m + ((a & 0xFFFFFF) ^ 2), 2); return v; }
uint32_t rd32(const uint8_t* m, uint32_t a) { uint32_t v; memcpy(&v, m + (a & 0xFFFFFF), 4); return v; }
void wr8(uint8_t* m, uint32_t a, uint8_t v) { m[(a & 0xFFFFFF) ^ 3] = v; }
void wr32(uint8_t* m, uint32_t a, uint32_t v) { memcpy(m + (a & 0xFFFFFF), &v, 4); }

// ---- the data file
struct Glyph { uint8_t advance; uint16_t rows[16]; };
struct Font { int height = 0, ascent = 0; std::vector<Glyph> glyphs; };
struct Name { uint8_t field; std::vector<uint16_t> stored; std::string text; };
enum Kind { kNone, kLabel, kDialogue, kChoice };

bool ready = false, tried = false;
std::vector<uint32_t> index_;
std::vector<Name> names;
Font fonts[3];                       // 12, 10 and 8 pixels high

uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
uint32_t data_size() { return uint32_t(srw64_english_data_end - srw64_english_data); }
bool read_at(uint32_t at, void* to, size_t n) {
    if (at > data_size() || n > data_size() - at) return false;
    memcpy(to, srw64_english_data + at, n);
    return true;
}

bool open_data() {
    if (tried) return ready;
    tried = true;
    const char* dir = getenv("SRW64_ENGLISH_DIR");
    const std::string base = dir ? dir : "sdmc:/3ds/SRW64";
    if (FILE* off = fopen((base + "/JAPANESE.TXT").c_str(), "rb")) { fclose(off); return false; }
    uint8_t h[40];
    if (!read_at(0, h, sizeof h) || memcmp(h, "SRWE", 4) || be32(h + 4) != 2) { fprintf(stderr, "SRW64_ENGLISH bad data: Japanese\n"); return false; }
    const uint32_t count = be32(h + 8), index_at = be32(h + 12), names_at = be32(h + 24), names_size = be32(h + 28),
                   fonts_at = be32(h + 32), fonts_size = be32(h + 36);
    if (count > 0x10000 || names_size > 0x4000 || fonts_size > 0x8000) return false;
    std::vector<uint8_t> b(count * 4);
    if (!read_at(index_at, b.data(), b.size())) return false;
    index_.resize(count);
    for (uint32_t i = 0; i < count; ++i) index_[i] = be32(&b[i * 4]);
    b.assign(names_size + 2, 0xFF);
    if (!read_at(names_at, b.data(), names_size)) return false;
    for (size_t p = 0; p < names_size && b[p] != 0xFF;) {
        Name n; n.field = b[p]; const int c = b[p + 1]; p += 2;
        for (int i = 0; i < c && p + 1 < names_size; ++i, p += 2) n.stored.push_back(uint16_t(b[p] << 8 | b[p + 1]));
        while (p < names_size && b[p]) n.text += char(b[p++]);
        ++p;
        names.push_back(n);
    }
    b.assign(fonts_size, 0);
    if (!read_at(fonts_at, b.data(), fonts_size)) return false;
    size_t p = 0;
    for (auto& f : fonts) {
        if (p + 4 > fonts_size) return false;
        f.height = b[p]; f.ascent = b[p + 1]; f.glyphs.resize(b[p + 2]); p += 4;
        for (auto& g : f.glyphs) {
            if (p + 33 > fonts_size) return false;
            g.advance = b[p++];
            for (auto& r : g.rows) { r = uint16_t(b[p] << 8 | b[p + 1]); p += 2; }
        }
    }
    ready = true;
    fprintf(stderr, "SRW64_ENGLISH ready: %u ids\n", unsigned(count));
    return true;
}

Kind kind_of(uint16_t id) { return id < index_.size() ? Kind(index_[id] >> 28) : kNone; }

// A record's text (it ends at a 0 byte, as the builder wrote it).
const std::string* text_of(uint16_t id) {
    static std::string text;
    const uint32_t entry = id < index_.size() ? index_[id] : 0, at = entry & 0x0FFFFFFF;
    if (!entry || at >= data_size()) return nullptr;
    const char* from = reinterpret_cast<const char*>(srw64_english_data) + at;
    text.assign(from, strnlen(from, data_size() - at));
    return &text;
}

// ---- names the player's save holds, in ROM glyphs
std::string rom_text(const std::vector<uint16_t>& units) {
    std::string out;
    for (const uint16_t u : units) {
        if (!u) { out += ' '; continue; }
        out += char(0x0E); out += char(0x40 | ((u >> 6) & 0x3F)); out += char(0x40 | (u & 0x3F));
    }
    return out;
}
std::string stored_name(const uint8_t* m, int token) {   // guest codes 0x124..0x12C
    static const uint32_t at[] = { 0x10F638, 0x10F650, 0x10F5F8, 0x10F618, 0x10F644, 0x10F674, 0x10F608, 0x10F628, 0x10F698 };
    static const uint8_t field[] = { 0, 1, 2, 3, 0, 1, 2, 3, 4 };
    std::vector<uint16_t> u;
    for (int i = 0; i < 20; ++i) {
        const uint16_t c = rd16(m, at[token] + 2 * i);
        if (c >= 0xFFFD) break;
        u.push_back(c);
    }
    while (!u.empty() && !u.back()) u.pop_back();
    size_t lead = 0;
    while (lead < u.size() && !u[lead]) ++lead;
    u.erase(u.begin(), u.begin() + lead);
    for (const auto& n : names) if (n.field == field[token] && n.stored == u) return n.text;
    return rom_text(u);
}
int name_label(uint16_t id) {      // the records the game swaps for a stored name
    if (uint16_t(id - 0x1137) < 4) return 0;
    if (uint16_t(id - 0x113B) < 4) return 4;
    if (uint16_t(id - 0x12A0) < 4) return 1;
    if (uint16_t(id - 0x12A4) < 4) return 5;
    return -1;
}
std::string with_names(const uint8_t* m, const std::string& t) {
    std::string out;
    for (size_t i = 0; i < t.size(); ++i) {
        const uint8_t c = uint8_t(t[i]);
        if (c == 0x0E && i + 2 < t.size()) { out.append(t, i, 3); i += 2; }
        else if (c >= 1 && c <= 9) out += stored_name(m, c - 1);
        else out += t[i];
    }
    return out;
}

// ---- typesetting
struct Cell { int glyph = -1; uint16_t rom = 0; int size = 1; };
Cell cell_at(const std::string& s, size_t i) {
    const uint8_t c = uint8_t(s[i]);
    if (c == 0x0E && i + 2 < s.size()) return { -1, uint16_t((s[i + 1] & 0x3F) << 6 | (s[i + 2] & 0x3F)), 3 };
    if (c >= 0x20 && c < 0x7F) return { c - 0x20, 0, 1 };
    if (c >= 0x80) return { c - 0x80 + 95, 0, 1 };
    return {};
}
int advance(const Font& f, const Cell& c) {
    if (c.rom) return c.rom < 0x13B ? 8 : 14;
    return c.glyph >= 0 && size_t(c.glyph) < f.glyphs.size() ? f.glyphs[c.glyph].advance : 0;
}
int width(const Font& f, const std::string& s) {
    int w = 0;
    for (size_t i = 0; i < s.size();) { const Cell c = cell_at(s, i); w += advance(f, c); i += c.size; }
    return w;
}
std::vector<std::string> lines_of(const std::string& s) {
    std::vector<std::string> out(1);
    for (const char c : s) if (c == '\n') out.emplace_back(); else out.back() += c;
    return out;
}
std::vector<std::string> wrap(const Font& f, const std::string& s, int room) {
    std::vector<std::string> out;
    for (const auto& given : lines_of(s)) {
        std::string line;
        for (size_t p = 0; p <= given.size();) {
            size_t e = given.find(' ', p);
            if (e == std::string::npos) e = given.size();
            const std::string word = given.substr(p, e - p), longer = line.empty() ? word : line + " " + word;
            if (!line.empty() && width(f, longer) > room) { out.push_back(line); line = word; }
            else line = longer;
            p = e + 1;
        }
        out.push_back(line);
    }
    return out;
}

struct Line { std::string text; int font, x, y, palette; };

// ---- strips: a drawn line's pixels in RDRAM, kept while it is shown
struct Strip { uint32_t used = 0; };
Strip strips[kStripCount];
std::unordered_map<uint32_t, int> strip_of;
uint32_t strip_key[kStripCount], frame = 100;

uint32_t hash(const std::string& s, uint32_t h) { for (const char c : s) h = (h ^ uint8_t(c)) * 16777619u; return h ? h : 1; }

void plot(uint8_t* row_bytes, int x, uint8_t v) {
    uint8_t& b = row_bytes[x >> 1];
    b = x & 1 ? uint8_t((b & 0xF0) | v) : uint8_t((b & 0x0F) | v << 4);
}
void rasterise(uint8_t* m, uint32_t at, const Line& l, int stride) {
    uint8_t pixels[kStripRows][kStripMax / 2];
    memset(pixels, 0, sizeof pixels);
    const Font& f = fonts[l.font];
    const int top = kBaseline - f.ascent;
    const int16_t handle = int16_t(rd16(m, kFontHandle));
    const uint32_t sheet = handle >= 0 && rd16(m, kHandles + handle * 20) == 1 ? rd32(m, kHandles + handle * 20 + 16) & 0xFFFFFF : 0;
    int x = 0;
    for (size_t i = 0; i < l.text.size();) {
        const Cell c = cell_at(l.text, i);
        const int a = advance(f, c);
        if (x + a > kStripMax) break;
        if (c.rom && sheet && c.rom < 0x597) {            // the ROM's own glyph, from the loaded font
            const bool narrow = c.rom < 0x13B;
            const int n = narrow ? c.rom : c.rom - 0x13B, across = narrow ? 63 : 36;
            const int sx = n % across * a, sy = n / across * 14 + (narrow ? 0 : 70);
            for (int r = 0; r < 14; ++r) for (int k = 0; k < a; ++k) {
                const uint8_t b = rd8(m, sheet + 8 + (sy + r) * 252 + (sx + k) / 2);
                plot(pixels[r], x + k, (sx + k) & 1 ? b & 15 : b >> 4);
            }
        } else if (c.glyph >= 0 && size_t(c.glyph) < f.glyphs.size()) {
            const Glyph& g = f.glyphs[c.glyph];
            for (int r = 0; r < 16 && top + r < kStripRows; ++r)
                for (int k = 0; k < 16 && x + k < kStripMax; ++k) if ((g.rows[r] & (0x8000 >> k)) && top + r >= 0) plot(pixels[top + r], x + k, 1);
        }
        x += a; i += c.size;
    }
    for (int r = 0; r < kStripRows; ++r) for (int k = 0; k < stride; ++k) wr8(m, at + r * stride + k, pixels[r][k]);
}
// The line's strip address, or 0 when every strip is on a frame still being drawn.
uint32_t strip(uint8_t* m, const Line& l, int stride) {
    const uint32_t key = hash(l.text, 2166136261u ^ uint32_t(l.font + 1) * 0x9E3779B9u);
    const auto found = strip_of.find(key);
    int n = -1;
    if (found != strip_of.end()) {
        n = found->second;
        strips[n].used = frame;
        if (rd32(m, kStrips + n * kStripSize + kStripKey) == key) return kStrips + n * kStripSize;   // else a state was loaded
    } else {
        for (int i = 0; i < int(kStripCount); ++i) if (strips[i].used + 6 <= frame && (n < 0 || strips[i].used < strips[n].used)) n = i;
        if (n < 0) return 0;
        const auto old = strip_of.find(strip_key[n]);
        if (old != strip_of.end() && old->second == n) strip_of.erase(old);
        strip_of[key] = n; strip_key[n] = key; strips[n].used = frame;
    }
    const uint32_t at = kStrips + n * kStripSize;
    rasterise(m, at, l, stride);
    wr32(m, at + kStripKey, key);
    return at;
}

// ---- display list, the original's own commands (8008DC40)
struct List {
    uint8_t* m; uint32_t at;
    void put(uint32_t a, uint32_t b) { wr32(m, at, a); wr32(m, at + 4, b); at += 8; }
};
void emit(uint8_t* m, List& out, const std::vector<Line>& lines) {
    out.put(0xE3000C00, 0); out.put(0xD7000002, 0xFFFFFFFF); out.put(0xFCFFFFFF, 0xFFFCF279);
    out.put(0xFA000000, 0xFF); out.put(0xE3001001, 0x8000);
    int palette = -1;
    for (const Line& l : lines) {
        int w = width(fonts[l.font], l.text);
        if (w <= 0 || l.x < 0 || l.y < 0 || l.x >= 320 || l.y >= 240) continue;
        w = std::min(std::min(w, kStripMax), 320 - l.x);
        const int stride = (std::min(width(fonts[l.font], l.text), kStripMax) + 15) / 16 * 8;    // bytes a row, whole TMEM words
        if (l.palette != palette) {
            const int16_t h = int16_t(rd16(m, kPalettes + 2 * (l.palette & 7)));
            if (h < 0) continue;
            const uint32_t data = rd32(m, kHandles + h * 20 + 16);
            if (!data) continue;
            palette = l.palette;
            out.put(0xFD100000, data + 8); out.put(0xE8000000, 0); out.put(0xF5000100, 0x07000000);
            out.put(0xE6000000, 0); out.put(0xF0000000, 0x0703C000); out.put(0xE7000000, 0);
        }
        const uint32_t at = strip(m, l, stride);
        if (!at) continue;
        out.put(0xFD480000 | (stride - 1), 0x80000000 | at);
        out.put(0xF5480000 | (stride / 8) << 9, 0x07000000);
        out.put(0xE6000000, 0);
        out.put(0xF4000000, 0x07000000 | ((stride - 1) << 2) << 12 | (kStripRows - 1) << 2);
        out.put(0xE7000000, 0);
        out.put(0xF5400000 | (stride / 8) << 9, 0);
        out.put(0xF2000000, ((stride * 2 - 1) << 2) << 12 | (kStripRows - 1) << 2);
        out.put(0xE4000000 | ((l.x + w) << 2) << 12 | ((l.y + kStripRows) << 2), (l.x << 2) << 12 | (l.y << 2));
        out.put(0xE1000000, 0);
        out.put(0xF1000000, 0x04000400);
    }
    out.put(0xE3000C00, 0x80000); out.put(0xE3001201, 0x2000); out.put(0xE7000000, 0);
}

// ---- what is on the screen
struct Shown { std::vector<uint16_t> units; std::vector<int> widths; };
int unit_width(uint16_t u) { return u && u >= 0x13B ? 14 : 8; }

// Text in a box: the largest font (from `first`) that fits, its lines spread over the height.
void set_box(std::vector<Line>& out, const std::string& text, int first, int x, int y, int room, int height, int pitch_max, int palette) {
    static const int least[3] = { 12, 10, 8 };
    for (int f = first; f < 3; ++f) {
        const auto lines = wrap(fonts[f], text, room);
        const int n = int(lines.size());
        const int pitch = n > 1 ? std::min(pitch_max, (height - least[f]) / (n - 1)) : pitch_max;
        bool fits = pitch >= least[f];
        for (const auto& l : lines) fits &= width(fonts[f], l) <= room;
        if (!fits && f < 2) continue;
        // One line stands where the original's stood; more start at the box's top.
        const int step = std::max(pitch, 7), lead = n == 1 || pitch == pitch_max ? 0 : -std::max(0, kBaseline - (least[f] - 2));
        for (int i = 0; i < n; ++i) out.push_back({ lines[i], f, x, std::max(0, y + lead + i * step), palette });
        return;
    }
}

std::unordered_map<uint16_t, uint32_t> loaded;   // a record's own glyphs, as the game last loaded them

uint32_t label_hash(const uint8_t* m, uint32_t p) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < 128; ++i) { const uint16_t u = rd16(m, p + 12 + 2 * i); if (u == 0xFFFF) break; h = (h ^ u) * 16777619u; }
    return h;
}

// How far a label may reach: the next label or number on its rows, else the screen's edge.
int room_for(const uint8_t* m, uint32_t self, int x, int y) {
    int end = 316;
    for (uint32_t n = 0; n < kLabelCount; ++n) {
        const uint32_t p = kLabels + n * kLabelSize;
        if (p == self || !rd8(m, p + 2) || rd16(m, p + 12) == 0xFFFF) continue;
        const int ox = int(rd32(m, p + 4)), oy = int(rd32(m, p + 8));
        if (ox > x + 4 && abs(oy - y) < 10) end = std::min(end, ox - 3);
    }
    for (uint32_t n = 0; n < 20; ++n) {
        const uint32_t p = 0x1613E0 + n * 8;
        if (!rd8(m, p)) continue;
        const int ox = rd16(m, p + 4), oy = rd16(m, p + 6);
        if (ox > x + 4 && abs(oy - y) < 10) end = std::min(end, ox - 3);
    }
    return end - x;
}

bool label(uint8_t* m, uint32_t p, std::vector<Line>& out) {
    const uint16_t id = rd16(m, p);
    const int name = name_label(id);
    if (kind_of(id) != kLabel && name < 0) return false;
    if (name < 0) {
        const auto known = loaded.find(id);
        if (known == loaded.end() ? id == 0 : known->second != label_hash(m, p)) return false;   // printed over, or not this record
    }
    const int x = int(rd32(m, p + 4)), y = int(rd32(m, p + 8)), palette = rd8(m, p + 3);
    std::string text;
    if (name >= 0) text = stored_name(m, name);
    else { const auto* t = text_of(id); if (!t) return false; text = with_names(m, *t); }
    // The original's lines and its runs between two blanks or more (room for a number).
    struct Run { int line, x, end; };
    std::vector<Run> runs;
    int rows = 1, cx = 0, wide = 0, blanks = 2;
    for (int i = 0; i < 128; ++i) {
        const uint16_t u = rd16(m, p + 12 + 2 * i);
        if (u == 0xFFFF || u == 0xFFFD) break;
        if (u == 0xFFFE) { ++rows; cx = 0; blanks = 2; continue; }
        if (u) { if (blanks >= 2) runs.push_back({ rows - 1, cx, 0 }); blanks = 0; runs.back().end = cx + unit_width(u); wide = std::max(wide, runs.back().end); }
        else ++blanks;
        cx += unit_width(u);
    }
    if (runs.empty()) return false;
    const int room = std::max(room_for(m, p, x, y), wide);
    if (rows > 1) { set_box(out, text, 0, x, y, std::min(room, std::max(wide, 200)), rows * 14, 14, palette); return true; }
    std::vector<std::string> parts;
    for (size_t i = 0; i < text.size();) {
        while (i < text.size() && text[i] == ' ') ++i;
        const size_t e = text.find("  ", i);
        if (i < text.size()) parts.push_back(text.substr(i, e == std::string::npos ? e : e - i));
        if (e == std::string::npos) break;
        i = e;
    }
    if (parts.empty()) return true;
    if (runs.size() > 1 && parts.size() == 1 && text.compare(0, 2, "  ") == 0) {   // "  unit(s) ...": after the number
        set_box(out, parts[0], 0, x + runs[1].x, y, room - runs[1].x, 14, 14, palette);
        return true;
    }
    if (parts.size() != runs.size()) { parts.assign(1, text.substr(text.find_first_not_of(' '))); }
    for (size_t i = 0; i < parts.size(); ++i) {
        const int limit = i + 1 < parts.size() ? runs[i + 1].x - 3 : room;
        // One line, whatever its length: no wrapping in a single-line label.
        int f = 0;
        while (f < 2 && width(fonts[f], parts[i]) > limit - runs[i].x) ++f;
        out.push_back({ parts[i], f, x + runs[i].x, y, palette });
    }
    return true;
}

bool body(uint8_t* m, uint32_t p, std::vector<Line>& out) {
    const uint16_t id = rd16(m, p);
    const Kind kind = kind_of(id);
    if (kind == kNone) return false;
    const auto* t = text_of(id);
    if (!t) return false;
    const int x = int(rd32(m, p + 4)), y = int(rd32(m, p + 8)), palette = rd8(m, p + 3);
    const int page = rd8(m, p + 0x214) ? rd8(m, p + 0x215) : 0;
    size_t from = 0;
    for (int i = 0; i < page; ++i) { const size_t e = t->find('\f', from); if (e == std::string::npos) break; from = e + 1; }
    const std::string text = with_names(m, t->substr(from, t->find('\f', from) - from));
    if (kind == kDialogue) { set_box(out, text, 0, x, y, 184, 38, 16, palette); return true; }
    if (kind == kChoice) {
        const auto rows = lines_of(text);
        for (size_t i = 0; i < rows.size(); ++i) {
            int f = 1;
            while (f < 2 && width(fonts[f], rows[i]) > 170) ++f;
            out.push_back({ rows[i], f, x + 6, y + int(i) * 16, palette });
        }
        return true;
    }
    int rows = 1;
    for (int i = 0; i < 256; ++i) { const uint16_t u = rd16(m, p + 12 + 2 * i); if (u == 0xFFFF) break; rows += u == 0xFFFE; }
    set_box(out, text, 0, x, y, std::min(270, 314 - x), rows * 16, 16, palette);
    return true;
}

void pass(uint8_t* m, recomp_context* ctx, bool front) {
    void (*const original)(uint8_t*, recomp_context*) = front ? srw64_original_text_front : srw64_original_text_back;
    if (!open_data()) { original(m, ctx); return; }
    if (!front) ++frame;
    std::vector<Line> lines;
    std::vector<std::pair<uint32_t, uint8_t>> hidden;
    if (!front) for (uint32_t n = 0; n < kBodyCount; ++n) {
        const uint32_t p = kBodies + n * kBodySize; const uint8_t type = rd8(m, p + 2);
        if (type >= 1 && type <= 3 && body(m, p, lines)) hidden.push_back({ p + 2, type });
    }
    for (uint32_t n = 0; n < kLabelCount; ++n) {
        const uint32_t p = kLabels + n * kLabelSize; const uint8_t type = rd8(m, p + 2);
        if ((type == 3 || type == (front ? 2 : 1)) && label(m, p, lines)) hidden.push_back({ p + 2, type });
    }
    const uint32_t head = uint32_t(ctx->r4), begin = rd32(m, head);
    for (const auto& h : hidden) wr8(m, h.first, 0);
    original(m, ctx);
    for (const auto& h : hidden) wr8(m, h.first, h.second);
    const uint32_t end = rd32(m, head);
    if (lines.empty() || end - begin <= 40) return;      // 40: text drawing is switched off this frame
    List list{ m, end - 24 };                            // over the three commands that end the pass; emit writes them again
    emit(m, list, lines);
    wr32(m, head, list.at);
}

}   // namespace

extern "C" void resident_func_8008DC40(uint8_t* rdram, recomp_context* ctx) { pass(rdram, ctx, false); }
extern "C" void resident_func_8008EB5C(uint8_t* rdram, recomp_context* ctx) { pass(rdram, ctx, true); }

// 8008CF14(slot, record, x, y, palette): a label's record into its slot. Its glyphs are
// remembered, so a label the game later prints over is recognised and left alone.
extern "C" void resident_func_8008CF14(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t slot = uint8_t(ctx->r4);
    const uint16_t id = uint16_t(ctx->r5);
    srw64_original_label_load(rdram, ctx);
    if (slot < kLabelCount && name_label(id) < 0) loaded[id] = label_hash(rdram, kLabels + slot * kLabelSize);
}
