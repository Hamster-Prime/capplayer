// Only the unmodified single-input vs-mlrt rife_v2 4.26 export has this
// identity. A matching filename and tensor shapes alone do not identify weights.
#pragma once
#include <windows.h>
#include <bcrypt.h>
#include <array>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace cap::detail {
inline std::vector<unsigned char> readRifeModel(const std::filesystem::path& model) {
    constexpr size_t size=22748049;
    constexpr std::array<UCHAR,32> expected{
        0xaf,0x25,0x76,0x2d,0xfe,0xc0,0x2a,0x4b,0xbb,0x94,0x9d,0xec,0xea,0x63,0x98,0x8b,
        0x01,0xfa,0x56,0xc4,0x6c,0x0f,0xf9,0xdc,0x66,0xac,0x8e,0x2f,0x12,0xcb,0xb6,0x61};
    std::ifstream file(model,std::ios::binary|std::ios::ate);
    if(!file) throw std::runtime_error("RIFE: place rife_v2/rife_v4.26.onnx in runtime/rife, or use the offline RIFE installer");
    if(file.tellg()!=std::streamoff(size)) throw std::runtime_error("RIFE: incorrect model size; expected rife_v2 4.26");
    file.seekg(0);
    std::vector<unsigned char> bytes(size);
    if(!file.read(reinterpret_cast<char*>(bytes.data()),size) || file.peek()!=std::char_traits<char>::eof())
        throw std::runtime_error("RIFE: model read failed");
    BCRYPT_ALG_HANDLE alg{};
    if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)
        throw std::runtime_error("RIFE: SHA-256 provider unavailable");
    std::array<UCHAR,32> digest{};
    const auto status=BCryptHash(alg,nullptr,0,bytes.data(),static_cast<ULONG>(size),digest.data(),32);
    BCryptCloseAlgorithmProvider(alg,0);
    if(status<0 || digest!=expected) throw std::runtime_error("RIFE: model SHA-256 mismatch; expected rife_v2 4.26");
    return bytes;
}
}
