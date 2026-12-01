#include "fileutil.h"
#include <array>
#include <cstdio>
#include <fstream>
#include <iostream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

bool writeFileAtomic(const std::string& path, const std::vector<uint8_t>& data) {
    std::string tmp = path + ".tmp";
    {
        std::ofstream file(tmp, std::ios::binary | std::ios::trunc);
        if (!file) {
            std::cerr << "Error: Could not create " << tmp << "\n";
            return false;
        }
        file.write(reinterpret_cast<const char*>(data.data()), data.size());
        file.close();
        if (!file) {
            std::cerr << "Error: Could not write " << tmp << "\n";
            std::remove(tmp.c_str());
            return false;
        }
    }

#ifdef _WIN32
    // Replaces the old file in one step, it's only gone once the new one is in place
    bool ok = MoveFileExA(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
#else
    // rename already replaces the target atomically on POSIX
    bool ok = std::rename(tmp.c_str(), path.c_str()) == 0;
#endif
    if (!ok) {
        std::cerr << "Error: Could not replace " << path << "\n";
        std::remove(tmp.c_str());
        return false;
    }
    return true;
}

bool readFile(const std::string& path, std::vector<uint8_t>& data, size_t maxSize) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) return false;

    std::streamoff size = file.tellg();
    if (size < 0 || static_cast<uint64_t>(size) > maxSize) return false;

    data.resize(static_cast<size_t>(size));
    file.seekg(0, std::ios::beg);
    return static_cast<bool>(file.read(reinterpret_cast<char*>(data.data()), size));
}

uint32_t crc32(const uint8_t* data, size_t size) {
    // Built once, static init is thread safe
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320 ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();

    uint32_t crc = 0xFFFFFFFF;
    for (size_t i = 0; i < size; ++i) crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFF;
}