#ifndef STATE_H
#define STATE_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <vector>

// Save states are just every component's fields written back to back.
// Only numbers and arrays of numbers go through the templates. Structs are
// written one field at a time so a bad file can't put garbage in a bool.

template <typename T> struct IsPlain : std::integral_constant<bool, std::is_arithmetic<T>::value && !std::is_same<T, bool>::value> {};
template <typename T, size_t N> struct IsPlain<T[N]> : IsPlain<T> {};
template <typename T, size_t N> struct IsPlain<std::array<T, N>> : IsPlain<T> {};

class StateWriter {
public:
    template <typename T>
    void write(const T& value) {
        static_assert(IsPlain<T>::value, "write structs field by field");
        writeBytes(&value, sizeof(T));
    }

    // bools go out as one byte, 0 or 1
    void write(bool value) {
        uint8_t b = value ? 1 : 0;
        writeBytes(&b, 1);
    }

    void writeBytes(const void* src, size_t size) {
        const uint8_t* p = static_cast<const uint8_t*>(src);
        data.insert(data.end(), p, p + size);
    }

    const std::vector<uint8_t>& getData() const { return data; }

private:
    std::vector<uint8_t> data;
};

class StateReader {
public:
    StateReader(const std::vector<uint8_t>& data) : data(data), pos(0), ok(true) {}

    template <typename T>
    void read(T& value) {
        static_assert(IsPlain<T>::value, "read structs field by field");
        readBytes(&value, sizeof(T));
    }

    // Copying a random byte into a bool isn't allowed, so check it's 0 or 1 first
    void read(bool& value) {
        uint8_t b = 0;
        readBytes(&b, 1);
        if (b > 1) ok = false;
        value = (b == 1);
    }

    void readBytes(void* dst, size_t size) {
        if (!ok || pos + size > data.size()) {
            ok = false;
            std::memset(dst, 0, size);
            return;
        }
        std::memcpy(dst, data.data() + pos, size);
        pos += size;
    }

    void fail() { ok = false; }
    bool isOk() const { return ok; }
    bool atEnd() const { return pos == data.size(); }

private:
    const std::vector<uint8_t>& data;
    size_t pos;
    bool ok;
};

#endif