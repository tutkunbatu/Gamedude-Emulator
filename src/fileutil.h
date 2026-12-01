#ifndef FILEUTIL_H
#define FILEUTIL_H

#include <cstdint>
#include <string>
#include <vector>

// Writes to <path>.tmp and then swaps it in place of path in one step, so the
// old file stays intact if anything fails along the way
bool writeFileAtomic(const std::string& path, const std::vector<uint8_t>& data);

// Reads a whole file, fails if it's bigger than maxSize
bool readFile(const std::string& path, std::vector<uint8_t>& data, size_t maxSize);

// CRC-32 (same as zip/png), used to tell ROMs apart
uint32_t crc32(const uint8_t* data, size_t size);

#endif