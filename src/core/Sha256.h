#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace stockdeepin {

class Sha256 {
public:
    Sha256();
    void Update(const uint8_t* data, size_t len);
    std::string FinalHex();

    static std::string Hex(const std::string& data);
    static bool FileHex(const std::string& file_path, std::string& out_hex);

private:
    void Transform(const uint8_t block[64]);

    uint32_t state_[8]{};
    uint64_t bit_len_ = 0;
    uint8_t buffer_[64]{};
    size_t buffer_len_ = 0;
};

} // namespace stockdeepin
