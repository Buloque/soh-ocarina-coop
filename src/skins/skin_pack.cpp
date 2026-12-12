#include "skins/skin_pack.h"
#include "core/logger.h"

#include "miniz.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>

namespace coop {
namespace {

namespace fs = std::filesystem;

constexpr std::uint64_t kMaximumSource = 64ull * 1024 * 1024;
constexpr std::uint64_t kMaximumTransfer = 32ull * 1024 * 1024; // limit of the co-op skin transfer
constexpr std::uint64_t kMaximumUnpacked = 192ull * 1024 * 1024; // all entries of one zip (zip bombs)
constexpr unsigned kMaximumEntries = 16384;

using Entries = std::map<std::string, std::string>; // name without "alt/" -> content

std::string Utf8(const fs::path& p) {
    const auto text = p.u8string();
    return std::string(text.begin(), text.end());
}

std::string Lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool EndsWith(const std::string& s, const char* suffix) {
    const std::size_t n = std::strlen(suffix);
    return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

bool ReadFile(const fs::path& path, std::string& out) {
    std::error_code ec;
    const auto size = fs::file_size(path, ec);
    if (ec || size > kMaximumSource) return false;
    std::ifstream in(path, std::ios::binary);
    out.resize(static_cast<std::size_t>(size));
    return in && (size == 0 || in.read(out.data(), static_cast<std::streamsize>(size)));
}

// Calls visit(name, content) for every file of a zip held in memory whose name passes `wanted`.
template <typename Wanted, typename Visit>
bool ForEachZipEntry(const std::string& zipData, Wanted wanted, Visit visit) {
    mz_zip_archive zip{};
    if (!mz_zip_reader_init_mem(&zip, zipData.data(), zipData.size(), 0)) return false;
    bool ok = true;
    const unsigned count = mz_zip_reader_get_num_files(&zip);
    std::uint64_t unpacked = 0;
    ok = count <= kMaximumEntries;
    for (unsigned i = 0; i < count && ok; ++i) {
        mz_zip_archive_file_stat stat;
        if (!mz_zip_reader_file_stat(&zip, i, &stat)) {
            ok = false;
            break;
        }
        std::string name = stat.m_filename;
        std::replace(name.begin(), name.end(), '\\', '/');
        if (stat.m_is_directory || name.empty() || name.back() == '/' || !wanted(name)) continue;
        unpacked += std::min<std::uint64_t>(stat.m_uncomp_size, kMaximumUnpacked + 1);
        if (stat.m_uncomp_size > kMaximumSource || unpacked > kMaximumUnpacked) {
            ok = false;
            break;
        }
        std::string data(static_cast<std::size_t>(stat.m_uncomp_size), '\0');
        if (!data.empty() && !mz_zip_reader_extract_to_mem(&zip, i, data.data(), data.size(), 0)) {
            ok = false;
            break;
        }
        visit(name, std::move(data));
    }
    mz_zip_reader_end(&zip);
    return ok;
}

// Binary resources that hold paths (display list, skeleton, limb) cannot be moved under a prefix.
bool IsBinaryWithPaths(const std::string& data) {
    if (data.size() < 8 || data[0] != 0) return false;
    std::uint32_t type = 0;
    std::memcpy(&type, data.data() + 4, 4);
    return type == 0x4F444C54u /* ODLT */ || type == 0x4F534B4Cu /* OSKL */ || type == 0x4F534C42u /* OSLB */;
}

// A voice entry is read by the audio thread as a sample, so it must really be one.
bool IsAudioSample(const std::string& data) {
    if (data.rfind("<Sample", 0) == 0) return true;
    return data.size() >= 8 && data[0] == 0 && data.compare(4, 4, "PMSO") == 0; // OSMP
}

bool IsPackResourceName(const std::string& s) { // SafeName + "_%08x"
    if (s.size() < 10 || s.size() > 73 || s[s.size() - 9] != '_') return false;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (i >= s.size() - 8 ? !std::isxdigit(c) : !(std::isalnum(c) || c == '-' || c == '_')) return false;
    }
    return true;
}

// Points every quoted reference to an entry of the pack at its new place. References to the game stay as they are.
std::string RewriteReferences(const std::string& xml, const Entries& entries, const std::string& prefix) {
    std::string out;
    std::size_t copied = 0;
    std::size_t at = 0;
    while ((at = xml.find("=\"", at)) != std::string::npos) {
        std::size_t begin = at + 2;
        const std::size_t end = xml.find('"', begin);
        if (end == std::string::npos) break;
        if (xml.compare(begin, 7, "__OTR__") == 0) begin += 7;
        std::string value = xml.substr(begin, end - begin);
        const bool alt = value.rfind("alt/", 0) == 0;
        if (alt) value.erase(0, 4);
        if (entries.count(value) != 0) {
            out.append(xml, copied, begin - copied);
            out += prefix;
            out += value;
            copied = end;
        }
        at = end + 1;
    }
    out.append(xml, copied, std::string::npos);
    return out;
}

std::string SafeName(const std::string& name) {
    std::string out;
    for (const char c : name) {
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
        if (ok) out += c;
        else if (!out.empty() && out.back() != '_') out += '_';
        if (out.size() >= 64) break; // long enough that a downloaded zip keeps the pack name
    }
    while (!out.empty() && out.back() == '_') out.pop_back();
    return out.empty() ? "pack" : out;
}

std::uint32_t Hash(const Entries& entries) {
    std::uint32_t h = 2166136261u;
    const auto feed = [&](const std::string& s) {
        for (const unsigned char c : s) h = (h ^ c) * 16777619u;
        h = (h ^ 0xFFu) * 16777619u;
    };
    for (const auto& [name, data] : entries) {
        feed(name);
        feed(data);
    }
    return h;
}

bool WriteArchive(const fs::path& path, const std::string& prefix, const Entries& entries) {
    mz_zip_archive zip{};
    if (!mz_zip_writer_init_heap(&zip, 0, 0)) return false;
    bool ok = true;
    for (const auto& [name, data] : entries) {
        const bool xml = !data.empty() && data[0] == '<';
        const std::string content = xml ? RewriteReferences(data, entries, prefix) : data;
        ok = mz_zip_writer_add_mem(&zip, (prefix + name).c_str(), content.data(), content.size(),
                                   MZ_DEFAULT_COMPRESSION) != 0;
        if (!ok) break;
    }
    void* buffer = nullptr;
    std::size_t size = 0;
    ok = ok && mz_zip_writer_finalize_heap_archive(&zip, &buffer, &size);
    mz_zip_writer_end(&zip);
    if (ok) {
        fs::path part = path;
        part += L".part";
        {
            std::ofstream out(part, std::ios::binary | std::ios::trunc);
            out.write(static_cast<const char*>(buffer), static_cast<std::streamsize>(size));
            ok = static_cast<bool>(out);
        }
        std::error_code ec;
        if (ok) fs::rename(part, path, ec);
        ok = ok && !ec;
    }
    mz_free(buffer);
    return ok;
}

// The file names that make a zip a skin pack.
bool IsPackFileName(const std::string& path) {
    const std::string name = Lower(path.substr(path.find_last_of("/\\") + 1));
    if (!EndsWith(name, ".o2r")) return false;
    for (const char* mark : { "-adult-model", "-adult-voice", "-child-model", "-child-voice" }) {
        if (name.find(mark) != std::string::npos) return true;
    }
    return false;
}

// Reads only the list of names, so unrelated (and large) zips are never loaded.
bool IsPackZip(const fs::path& path) {
    FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"rb") != 0 || file == nullptr) return false;
    mz_zip_archive zip{};
    bool found = false;
    if (mz_zip_reader_init_cfile(&zip, file, 0, 0)) {
        const unsigned count = std::min(mz_zip_reader_get_num_files(&zip), kMaximumEntries);
        for (unsigned i = 0; i < count && !found; ++i) {
            mz_zip_archive_file_stat stat;
            found = mz_zip_reader_file_stat(&zip, i, &stat) && !stat.m_is_directory && IsPackFileName(stat.m_filename);
        }
        mz_zip_reader_end(&zip);
    }
    std::fclose(file);
    return found;
}

bool BuildOne(const fs::path& source, const std::string& name, const fs::path& cacheDir, SkinPack& pack,
              std::string& problem) {
    // The .o2r files of the pack, ordered by name so the result does not depend on the order inside the zip.
    std::map<std::string, std::string> archives;
    std::error_code ec;
    std::string zipData;
    if (!ReadFile(source, zipData) ||
        !ForEachZipEntry(zipData, [](const std::string& n) { return EndsWith(Lower(n), ".o2r"); },
                         [&](const std::string& n, std::string data) { archives[n] = std::move(data); })) {
        problem = "zip inválido ou maior que 64 MB";
        return false;
    }

    Entries entries;
    Entries alternates; // "alt/" entries win over the plain ones
    for (const auto& [file, data] : archives) {
        if (!ForEachZipEntry(data, [](const std::string&) { return true; },
                             [&](const std::string& n, std::string content) {
                                 if (n.rfind("alt/", 0) == 0) alternates[n.substr(4)] = std::move(content);
                                 else entries[n] = std::move(content);
                             })) {
            problem = "arquivo .o2r inválido: " + file;
            return false;
        }
    }
    for (auto& [n, content] : alternates) entries[n] = std::move(content);

    for (const auto& [n, content] : entries) {
        if (IsBinaryWithPaths(content)) {
            problem = "modelo em formato binário não é suportado (" + n + ")";
            return false;
        }
        const bool voice = n.rfind("audio/samples/", 0) == 0 && EndsWith(n, "_META");
        if (n.rfind("objects/object_link_boy/", 0) == 0) pack.hasAdult = true;
        if (n.rfind("objects/object_link_child/", 0) == 0) pack.hasChild = true;
        if (voice && !IsAudioSample(content)) {
            problem = "amostra de voz inválida (" + n + ")";
            return false;
        }
        if (voice) pack.hasVoice = true;
    }
    if (!pack.hasAdult && !pack.hasChild && !pack.hasVoice) {
        problem = "não contém modelo nem voz do Link";
        return false;
    }

    char hash[16];
    std::snprintf(hash, sizeof(hash), "_%08x", Hash(entries));
    pack.name = name;
    pack.resource = SafeName(name) + hash;
    const fs::path archive = cacheDir / (pack.resource + kSkinPackSuffix);
    if (!fs::exists(archive, ec)) {
        fs::create_directories(cacheDir, ec);
        if (!WriteArchive(archive, pack.resource + "/", entries)) {
            problem = "não foi possível gravar o cache";
            return false;
        }
        Logger::Info("Skin pack built: " + name + " -> " + pack.resource + kSkinPackSuffix);
    }
    {
        std::ofstream sidecar(cacheDir / (pack.resource + ".src"), std::ios::binary | std::ios::trunc);
        sidecar << Utf8(source);
    }
    const auto size = fs::file_size(archive, ec);
    if (!ec && size > kMaximumTransfer) {
        problem = "maior que 32 MB, os outros jogadores não vão receber";
    }
    pack.archivePath = archive.string();
    return true;
}

} // namespace

bool SaveReceivedSkinPack(const std::string& zipData, const std::string& fileName, const fs::path& outPath) {
    const std::size_t suffix = std::strlen(kSkinPackSuffix);
    if (!EndsWith(fileName, kSkinPackSuffix)) return false;
    const std::string resource = fileName.substr(0, fileName.size() - suffix);
    if (!IsPackResourceName(resource)) return false;
    const std::string prefix = resource + "/";
    try {
        Entries entries;
        bool accepted = true;
        const bool read = ForEachZipEntry(
            zipData, [](const std::string&) { return true; },
            [&](const std::string& n, std::string data) {
                const bool sample = n.find("/audio/samples/") != std::string::npos && EndsWith(n, "_META");
                if (n.rfind(prefix, 0) != 0 || n.find("..") != std::string::npos || IsBinaryWithPaths(data) ||
                    (sample && !IsAudioSample(data))) {
                    accepted = false;
                    return;
                }
                entries[n] = std::move(data);
            });
        return read && accepted && !entries.empty() && WriteArchive(outPath, "", entries);
    } catch (const std::exception& e) {
        Logger::Warn("Skin pack " + fileName + ": " + e.what());
        return false;
    }
}

std::vector<SkinPack> BuildSkinPacks(const fs::path& gameDir, std::vector<std::string>& problems) {
    std::vector<SkinPack> packs;
    std::error_code ec;
    const fs::path root = gameDir / L"mods" / L"Skins"; // Windows matches "skins" too
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        const fs::path& path = it->path();
        std::error_code entryError;
        if (!it->is_regular_file(entryError) || Lower(Utf8(path.extension())) != ".zip") continue;
        const std::string name = Utf8(path.stem());
        SkinPack pack;
        std::string problem;
        try {
            if (!IsPackZip(path)) continue;
            if (BuildOne(path, name, SkinPackCacheDir(gameDir), pack, problem)) packs.push_back(std::move(pack));
        } catch (const std::exception& e) {
            problem = e.what();
        }
        if (!problem.empty()) {
            problems.push_back("Pacote " + name + ": " + problem);
            Logger::Warn("Skin pack " + name + ": " + problem);
        }
    }
    return packs;
}

bool HasLoosePackFiles(const fs::path& gameDir) {
    std::error_code ec;
    for (fs::recursive_directory_iterator it(gameDir / L"mods", ec), end; !ec && it != end; it.increment(ec)) {
        if (IsPackFileName(Utf8(it->path().filename()))) return true;
    }
    return false;
}

} // namespace coop
