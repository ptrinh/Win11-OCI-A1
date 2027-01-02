// Clean-room AppxManifest.xml parser, <PackageDependency> graph resolver, and volatile
// HKLM\SOFTWARE\Microsoft\WindowsRuntime\ActivatableClassId registration.
#include "appx.hpp"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include <unordered_set>

#include "fs.hpp"
#include "log.hpp"
#include "nt/token.hpp"
#include "registry.hpp"

namespace pn {

namespace {

std::u16string family_from_full(const std::u16string& full) {
    const size_t first = full.find(u'_'), last = full.rfind(u'_');
    if (first == std::u16string::npos || last == std::u16string::npos || first == last) return {};
    return full.substr(0, first) + full.substr(last);
}

std::array<u8, 32> sha256_bytes(const u8* data, size_t len) {
    static constexpr u32 k[64] = {
        0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
        0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
        0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
        0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
        0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
        0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
        0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
        0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
    };
    std::array<u32, 8> h{0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                         0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
    std::vector<u8> buf(data, data + len);
    buf.push_back(0x80);
    while ((buf.size() % 64) != 56) buf.push_back(0);
    const u64 bits = static_cast<u64>(len) * 8;
    for (int i = 7; i >= 0; --i) buf.push_back(static_cast<u8>(bits >> (i * 8)));
    for (size_t off = 0; off < buf.size(); off += 64) {
        u32 w[64]{};
        for (int i = 0; i < 16; ++i)
            w[i] = (u32(buf[off + i * 4]) << 24) | (u32(buf[off + i * 4 + 1]) << 16) |
                   (u32(buf[off + i * 4 + 2]) << 8) | u32(buf[off + i * 4 + 3]);
        for (int i = 16; i < 64; ++i) {
            const u32 s0 = std::rotr(w[i - 15], 7) ^ std::rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const u32 s1 = std::rotr(w[i - 2], 17) ^ std::rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        u32 a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            const u32 S1 = std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25);
            const u32 ch = (e & f) ^ (~e & g);
            const u32 t1 = hh + S1 + ch + k[i] + w[i];
            const u32 S0 = std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22);
            const u32 maj = (a & b) ^ (a & c) ^ (b & c);
            const u32 t2 = S0 + maj;
            hh = g, g = f, f = e, e = d + t1, d = c, c = b, b = a, a = t1 + t2;
        }
        h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e, h[5] += f, h[6] += g, h[7] += hh;
    }
    std::array<u8, 32> out{};
    for (int i = 0; i < 8; ++i) {
        out[i * 4 + 0] = static_cast<u8>(h[i] >> 24);
        out[i * 4 + 1] = static_cast<u8>(h[i] >> 16);
        out[i * 4 + 2] = static_cast<u8>(h[i] >> 8);
        out[i * 4 + 3] = static_cast<u8>(h[i]);
    }
    return out;
}

std::u16string publisher_id(const std::u16string& publisher) {
    std::vector<u8> bytes;
    bytes.reserve(publisher.size() * 2);
    for (char16_t ch : publisher) {
        bytes.push_back(static_cast<u8>(ch & 0xFF));
        bytes.push_back(static_cast<u8>((ch >> 8) & 0xFF));
    }
    const auto digest = sha256_bytes(bytes.data(), bytes.size());
    static constexpr char kAlphabet[] = "0123456789abcdefghjkmnpqrstvwxyz";
    u64 bits = 0;
    for (int i = 0; i < 8; ++i) bits = (bits << 8) | digest[i];
    std::u16string out;
    out.reserve(13);
    for (int i = 0; i < 13; ++i) {
        const int shift = 64 - 5 * (i + 1);
        const u32 idx = shift >= 0 ? static_cast<u32>((bits >> shift) & 0x1F) : static_cast<u32>((bits << (-shift)) & 0x1F);
        out.push_back(static_cast<char16_t>(kAlphabet[idx]));
    }
    return out;
}

bool utf8_to_u16(std::string_view s, std::u16string& out) {
    out.clear();
    out.reserve(s.size());
    size_t i = 0;
    while (i < s.size()) {
        const u8 c = static_cast<u8>(s[i]);
        u32 cp = 0;
        size_t need = 0;
        if (c < 0x80) cp = c, need = 1;
        else if ((c & 0xE0) == 0xC0) cp = c & 0x1F, need = 2;
        else if ((c & 0xF0) == 0xE0) cp = c & 0x0F, need = 3;
        else if ((c & 0xF8) == 0xF0) cp = c & 0x07, need = 4;
        else return false;
        if (i + need > s.size()) return false;
        for (size_t j = 1; j < need; ++j) {
            const u8 cont = static_cast<u8>(s[i + j]);
            if ((cont & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (cont & 0x3F);
        }
        if ((need == 2 && cp < 0x80) || (need == 3 && cp < 0x800) || (need == 4 && cp < 0x10000) ||
            cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
            return false;
        if (cp <= 0xFFFF) {
            out.push_back(static_cast<char16_t>(cp));
        } else {
            cp -= 0x10000;
            out.push_back(static_cast<char16_t>(0xD800 + (cp >> 10)));
            out.push_back(static_cast<char16_t>(0xDC00 + (cp & 0x3FF)));
        }
        i += need;
    }
    return true;
}

std::string decode_xml_entities(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '&') {
            out.push_back(s[i]);
            continue;
        }
        const size_t semi = s.find(';', i + 1);
        if (semi == std::string_view::npos) {
            out.push_back(s[i]);
            continue;
        }
        const std::string_view ent = s.substr(i + 1, semi - i - 1);
        if (ent == "amp") out.push_back('&');
        else if (ent == "lt") out.push_back('<');
        else if (ent == "gt") out.push_back('>');
        else if (ent == "quot") out.push_back('"');
        else if (ent == "apos") out.push_back('\'');
        else out.append(s.substr(i, semi - i + 1));
        i = semi;
    }
    return out;
}

std::string_view trim_ascii(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<u8>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<u8>(s.back()))) s.remove_suffix(1);
    return s;
}

std::string strip_xml_comments(std::string_view xml) {
    std::string out;
    out.reserve(xml.size());
    size_t i = 0;
    while (i < xml.size()) {
        const size_t cstart = xml.find("<!--", i);
        if (cstart == std::string_view::npos) {
            out.append(xml.substr(i));
            break;
        }
        out.append(xml.substr(i, cstart - i));
        const size_t cend = xml.find("-->", cstart + 4);
        if (cend == std::string_view::npos) break;
        i = cend + 3;
    }
    return out;
}

std::string xml_attr(std::string_view tag, std::string_view attr) {
    for (size_t p = 0; (p = tag.find(attr, p)) != std::string_view::npos; p += attr.size()) {
        if (p == 0 || !std::isspace(static_cast<u8>(tag[p - 1]))) continue;
        size_t q = p + attr.size();
        while (q < tag.size() && std::isspace(static_cast<u8>(tag[q]))) ++q;
        if (q >= tag.size() || tag[q] != '=') continue;
        ++q;
        while (q < tag.size() && std::isspace(static_cast<u8>(tag[q]))) ++q;
        if (q >= tag.size() || (tag[q] != '"' && tag[q] != '\'')) continue;
        const char quote = tag[q++];
        const size_t close = tag.find(quote, q);
        if (close == std::string_view::npos) return {};
        return decode_xml_entities(tag.substr(q, close - q));
    }
    return {};
}

std::vector<std::string_view> xml_tags(std::string_view xml, std::string_view name) {
    std::vector<std::string_view> out;
    for (size_t p = 0; (p = xml.find(name, p)) != std::string_view::npos; p += name.size()) {
        const char before = p ? xml[p - 1] : 0;
        const size_t after_pos = p + name.size();
        if ((before != '<' && before != ':') || after_pos >= xml.size()) continue;
        const char after = xml[after_pos];
        if (!std::isspace(static_cast<u8>(after)) && after != '>' && after != '/') continue;
        const size_t end = xml.find('>', after_pos);
        if (end == std::string_view::npos) break;
        out.push_back(xml.substr(after_pos, end - after_pos));
    }
    return out;
}

// Returns the inner body of each <[ns:]name ...>...</[ns:]name> element (skipping self-closing tags).
std::vector<std::string_view> xml_elements(std::string_view xml, std::string_view name) {
    std::vector<std::string_view> out;
    for (size_t p = 0; (p = xml.find(name, p)) != std::string_view::npos; p += name.size()) {
        const char before = p ? xml[p - 1] : 0;
        const size_t after_pos = p + name.size();
        if ((before != '<' && before != ':') || after_pos >= xml.size()) continue;
        const char after = xml[after_pos];
        if (!std::isspace(static_cast<u8>(after)) && after != '>' && after != '/') continue;
        const size_t open_end = xml.find('>', after_pos);
        if (open_end == std::string_view::npos) break;
        if (open_end > after_pos && xml[open_end - 1] == '/') continue;  // self-closing
        const size_t body_start = open_end + 1;
        size_t close_pos = std::string_view::npos;
        for (size_t q = body_start; (q = xml.find(name, q)) != std::string_view::npos; q += name.size()) {
            const char cb = q ? xml[q - 1] : 0;
            const size_t ca_pos = q + name.size();
            if ((cb != '/' && cb != ':') || ca_pos >= xml.size()) continue;
            if (cb == ':' && (q < 2 || xml.rfind('/', q - 1) == std::string_view::npos)) continue;
            const size_t lt = xml.rfind('<', q);
            if (lt == std::string_view::npos || lt + 1 >= xml.size() || xml[lt + 1] != '/') continue;
            if (xml[ca_pos] != '>' && !std::isspace(static_cast<u8>(xml[ca_pos]))) continue;
            // Ensure only [ns:] lies between "</" and name.
            bool ok = true;
            for (size_t k = lt + 2; k < q; ++k) {
                if (xml[k] == '<' || xml[k] == '>') {
                    ok = false;
                    break;
                }
            }
            if (!ok) continue;
            close_pos = lt;
            break;
        }
        if (close_pos == std::string_view::npos) break;
        out.push_back(xml.substr(body_start, close_pos - body_start));
        p = close_pos;
    }
    return out;
}

bool read_manifest_file(const std::u16string& nt_path, std::string& xml) {
    ResolvedPath at;
    if (!nt_success(resolve_nt_path(nt_path, at)) || at.host.empty()) return false;
    int fd = ::open(at.host.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    struct stat sb;
    bool ok = fstat(fd, &sb) == 0 && S_ISREG(sb.st_mode) && sb.st_size > 0 && sb.st_size <= (1 << 20);
    if (ok) {
        xml.resize(static_cast<size_t>(sb.st_size));
        size_t got = 0;
        while (got < xml.size()) {
            const ssize_t r = ::read(fd, xml.data() + got, xml.size() - got);
            if (r <= 0) {
                ok = false;
                break;
            }
            got += static_cast<size_t>(r);
        }
    }
    ::close(fd);
    return ok;
}

std::u16string normalize_rel_path(std::u16string s) {
    for (char16_t& ch : s)
        if (ch == u'/') ch = u'\\';
    while (s.size() >= 2 && s[0] == u'.' && s[1] == u'\\') s.erase(0, 2);
    return s;
}

std::u16string nt_to_dos_path(std::u16string s) {
    if (s.rfind(u"\\??\\", 0) == 0) s.erase(0, 4);
    for (char16_t& ch : s)
        if (ch == u'/') ch = u'\\';
    return s;
}

bool bad_id_part(std::string_view s) {
    return s.empty() || s.find('/') != std::string_view::npos || s.find('\\') != std::string_view::npos;
}

std::array<u32, 4> parse_version(const std::u16string& v) {
    std::array<u32, 4> parts{};
    size_t idx = 0, pos = 0;
    while (idx < 4 && pos < v.size()) {
        u64 val = 0;
        bool any = false;
        while (pos < v.size() && v[pos] >= u'0' && v[pos] <= u'9') {
            val = val * 10 + static_cast<u32>(v[pos++] - u'0');
            any = true;
        }
        if (!any) break;
        parts[idx++] = static_cast<u32>(val);
        if (pos < v.size() && v[pos] == u'.') ++pos;
        else break;
    }
    return parts;
}

bool arch_compatible(const std::u16string& arch) {
    const std::u16string up = upcase(arch);
    return up == u"ARM64" || up == u"NEUTRAL";
}

u32 parse_threading(std::string_view model) {
    std::string lo;
    lo.reserve(model.size());
    for (char ch : model) lo.push_back(static_cast<char>(std::tolower(static_cast<u8>(ch))));
    if (lo == "sta") return 1;
    if (lo == "mta") return 2;
    return 0;  // "both"
}

bool parse_manifest(const std::u16string& manifest_dir, const std::string& raw_xml, const std::u16string& expected_full,
                    const std::u16string* exe_path, bool require_exe_match, bool parse_graph_fields, AppxPackage& out) {
    std::string_view view(raw_xml);
    if (view.size() >= 3 && u8(view[0]) == 0xEF && u8(view[1]) == 0xBB && u8(view[2]) == 0xBF) view.remove_prefix(3);
    const std::string xml = strip_xml_comments(view);

    const auto id_tags = xml_tags(xml, "Identity");
    if (id_tags.empty()) return false;
    const std::string name_s = xml_attr(id_tags[0], "Name");
    const std::string ver_s = xml_attr(id_tags[0], "Version");
    const std::string arch_s = xml_attr(id_tags[0], "ProcessorArchitecture");
    const std::string res_s = xml_attr(id_tags[0], "ResourceId");
    const std::string pub_s = xml_attr(id_tags[0], "Publisher");
    if (bad_id_part(name_s) || bad_id_part(ver_s) || bad_id_part(arch_s) || bad_id_part(pub_s)) return false;
    if (res_s.find('/') != std::string::npos || res_s.find('\\') != std::string::npos) return false;

    std::u16string name, ver, arch, res, pub;
    if (!utf8_to_u16(name_s, name) || !utf8_to_u16(ver_s, ver) || !utf8_to_u16(arch_s, arch) ||
        !utf8_to_u16(res_s, res) || !utf8_to_u16(pub_s, pub))
        return false;

    const std::u16string pub_id = publisher_id(pub);
    const std::u16string full = name + u"_" + ver + u"_" + arch + u"_" + res + u"_" + pub_id;
    const std::u16string family = name + u"_" + pub_id;
    if (std::count(full.begin(), full.end(), u'_') != 4) return false;
    if (!expected_full.empty() && upcase(expected_full) != upcase(full)) return false;

    std::u16string app_id;
    if (exe_path && exe_path->size() > manifest_dir.size() + 1) {
        const std::u16string rel_exe = upcase(normalize_rel_path(exe_path->substr(manifest_dir.size() + 1)));
        for (std::string_view tag : xml_tags(xml, "Application")) {
            const std::string exe_s = xml_attr(tag, "Executable");
            const std::string aid_s = xml_attr(tag, "Id");
            std::u16string exe_u16, aid_u16;
            if (!exe_s.empty() && !aid_s.empty() && utf8_to_u16(exe_s, exe_u16) && utf8_to_u16(aid_s, aid_u16) &&
                upcase(normalize_rel_path(exe_u16)) == rel_exe) {
                app_id = aid_u16;
                break;
            }
        }
    }
    if (app_id.empty()) {
        if (require_exe_match) return false;
        app_id = u"App";
    }

    out = AppxPackage{};
    out.full = full;
    out.family = family;
    out.app_id = app_id;
    out.dir = manifest_dir;
    out.version = ver;
    out.arch = arch;

    if (!parse_graph_fields) return true;

    for (std::string_view tag : xml_tags(xml, "PackageDependency")) {
        const std::string dname_s = xml_attr(tag, "Name");
        const std::string dver_s = xml_attr(tag, "MinVersion");
        const std::string dpub_s = xml_attr(tag, "Publisher");
        std::u16string dname, dver, dpub;
        if (bad_id_part(dname_s) || bad_id_part(dpub_s) || !utf8_to_u16(dname_s, dname) ||
            !utf8_to_u16(dver_s, dver) || !utf8_to_u16(dpub_s, dpub))
            continue;
        out.deps.push_back({dname, dver, dpub, dname + u"_" + publisher_id(dpub)});
    }

    const std::u16string dos_dir = nt_to_dos_path(manifest_dir);
    for (std::string_view body : xml_elements(xml, "InProcessServer")) {
        const auto paths = xml_elements(body, "Path");
        if (paths.empty()) continue;
        const std::string rel_s = decode_xml_entities(trim_ascii(paths[0]));
        std::u16string rel;
        if (rel_s.empty() || !utf8_to_u16(rel_s, rel)) continue;
        rel = normalize_rel_path(rel);
        if (rel.empty() || rel.front() == u'\\' || rel.find(u"..") != std::u16string::npos) continue;
        AppxInProcServer srv;
        srv.dll_path = dos_dir + u"\\" + rel;
        for (std::string_view ctag : xml_tags(body, "ActivatableClass")) {
            const std::string cid_s = xml_attr(ctag, "ActivatableClassId");
            const std::string model_s = xml_attr(ctag, "ThreadingModel");
            std::u16string cid;
            if (cid_s.empty() || cid_s.find('\\') != std::string::npos || !utf8_to_u16(cid_s, cid)) continue;
            srv.classes.push_back({cid, parse_threading(model_s)});
        }
        if (!srv.classes.empty()) out.inproc_servers.push_back(std::move(srv));
    }
    return true;
}

std::u16string windowsapps_parent(const std::u16string& path) {
    constexpr std::u16string_view marker = u"\\WINDOWSAPPS\\";
    const size_t at = upcase(path).find(marker);
    if (at == std::u16string::npos) return {};
    return path.substr(0, at + marker.size() - 1);  // without trailing backslash
}

void resolve_deps_recursive(AppxPackage& pkg, const std::u16string& apps_dir, std::unordered_set<std::u16string>& visited) {
    if (apps_dir.empty() || pkg.deps.empty()) return;
    ResolvedPath parent_rp;
    if (!nt_success(resolve_nt_path(apps_dir, parent_rp)) || parent_rp.host.empty()) return;

    std::vector<std::u16string> siblings;
    if (DIR* d = ::opendir(parent_rp.host.c_str())) {
        while (dirent* ent = ::readdir(d)) {
            if (ent->d_name[0] == '.') continue;
            std::u16string sname;
            if (!utf8_to_u16(ent->d_name, sname)) continue;
            if (std::count(sname.begin(), sname.end(), u'_') == 4) siblings.push_back(std::move(sname));
        }
        ::closedir(d);
    }
    if (siblings.empty()) return;

    for (const auto& dep : pkg.deps) {
        const std::u16string dep_fam_up = upcase(dep.family);
        const auto min_ver = parse_version(dep.min_version);
        bool have_best = false;
        AppxPackage best;
        std::array<u32, 4> best_ver{};
        bool best_arm64 = false;

        for (const auto& sib : siblings) {
            if (upcase(family_from_full(sib)) != dep_fam_up) continue;
            const std::u16string sib_dir = apps_dir + u"\\" + sib;
            std::string raw_xml;
            if (!read_manifest_file(sib_dir + u"\\AppxManifest.xml", raw_xml)) continue;
            AppxPackage cand;
            if (!parse_manifest(sib_dir, raw_xml, sib, nullptr, false, true, cand)) continue;
            if (upcase(cand.family) != dep_fam_up || !arch_compatible(cand.arch)) continue;
            const auto ver = parse_version(cand.version);
            if (ver < min_ver) continue;
            const bool is_arm64 = upcase(cand.arch) == u"ARM64";
            if (!have_best || ver > best_ver || (ver == best_ver && is_arm64 && !best_arm64)) {
                have_best = true;
                best = std::move(cand);
                best_ver = ver;
                best_arm64 = is_arm64;
            }
        }
        if (!have_best) continue;
        const std::u16string key = upcase(best.full);
        if (!visited.insert(key).second) continue;
        resolve_deps_recursive(best, apps_dir, visited);
        pkg.resolved_deps.push_back(std::move(best));
    }
}

void set_reg_sz(RegNode& node, const std::u16string& name, const std::u16string& val) {
    std::u16string terminated = val;
    terminated.push_back(u'\0');
    reg_set_value(node, name, reg::REG_SZ, reinterpret_cast<const u8*>(terminated.data()), terminated.size() * 2);
}

void set_reg_dword(RegNode& node, const std::u16string& name, u32 val) {
    reg_set_value(node, name, reg::REG_DWORD, reinterpret_cast<const u8*>(&val), sizeof(val));
}

void register_one_package(const AppxPackage& pkg, const std::u16string& base_key, size_t& cls_count, size_t& pkg_count) {
    if (!pkg.inproc_servers.empty()) ++pkg_count;
    for (const auto& srv : pkg.inproc_servers) {
        for (const auto& cls : srv.classes) {
            std::shared_ptr<RegNode> k;
            bool created = false;
            if (!nt_success(reg_create(base_key + u"\\" + cls.id, reg::OPTION_VOLATILE, u"", k, created)) || !k) continue;
            // All programs see these keys. What Windows has registered itself stays as it is.
            if (!created && !k->is_volatile) continue;
            set_reg_sz(*k, u"DllPath", srv.dll_path);
            set_reg_dword(*k, u"ActivationType", 0);
            set_reg_dword(*k, u"Threading", cls.threading);
            set_reg_dword(*k, u"TrustLevel", 0);
            ++cls_count;
        }
    }
    for (const auto& dep : pkg.resolved_deps) register_one_package(dep, base_key, cls_count, pkg_count);
}

}  // namespace

bool appx_resolve_package(const std::u16string& nt_exe_path, AppxPackage& out, bool resolve_graph) {
    out = AppxPackage{};
    const size_t last_sep = nt_exe_path.find_last_of(u"\\/");
    if (last_sep == std::u16string::npos) return false;
    const std::u16string exe_dir = nt_exe_path.substr(0, last_sep);
    const std::u16string fallback = package_name(nt_exe_path);
    if (fallback.empty()) return false;  // a manifest elsewhere is only a file: Windows gives an identity and dependency graph only to packages under WindowsApps

    std::u16string manifest_dir = exe_dir;
    std::string raw_xml;
    bool found_manifest = read_manifest_file(exe_dir + u"\\AppxManifest.xml", raw_xml);
    if (!found_manifest) {
        constexpr std::u16string_view marker = u"\\WINDOWSAPPS\\";
        const size_t at = upcase(nt_exe_path).find(marker);
        const size_t start = at + marker.size();
        const size_t end = nt_exe_path.find(u'\\', start);
        if (at != std::u16string::npos && end != std::u16string::npos) {
            const std::u16string pkg_root = nt_exe_path.substr(0, end);
            if (upcase(pkg_root) != upcase(exe_dir) && read_manifest_file(pkg_root + u"\\AppxManifest.xml", raw_xml)) {
                manifest_dir = pkg_root;
                found_manifest = true;
            }
        }
    }

    if (!found_manifest) {
        out.full = fallback;
        out.app_id = u"App";
        out.family = family_from_full(fallback);
        out.dir = manifest_dir;
        return true;
    }

    if (!parse_manifest(manifest_dir, raw_xml, fallback, &nt_exe_path, false, resolve_graph, out))
        return false;

    if (resolve_graph) {
        std::unordered_set<std::u16string> visited;
        visited.insert(upcase(out.full));
        resolve_deps_recursive(out, windowsapps_parent(nt_exe_path), visited);
    }
    return true;
}

size_t appx_register_activatable_classes(const AppxPackage& pkg, size_t* out_packages) {
    bool any = !pkg.inproc_servers.empty();
    if (!any) {
        for (const auto& d : pkg.resolved_deps)
            if (!d.inproc_servers.empty()) any = true;
    }
    if (!any) {
        if (out_packages) *out_packages = 0;
        return 0;
    }
    const std::u16string base = u"\\REGISTRY\\MACHINE\\SOFTWARE\\Microsoft\\WindowsRuntime\\ActivatableClassId";
    RegistryLock lk;
    std::shared_ptr<RegNode> parent;
    bool created = false;
    if (!nt_success(reg_create(u"\\REGISTRY\\MACHINE\\SOFTWARE\\Microsoft\\WindowsRuntime", 0, u"", parent, created)))
        return 0;
    if (!nt_success(reg_create(base, 0, u"", parent, created))) return 0;
    size_t cls_count = 0, pkg_count = 0;
    register_one_package(pkg, base, cls_count, pkg_count);
    if (out_packages) *out_packages = pkg_count;
    return cls_count;
}

}  // namespace pn
