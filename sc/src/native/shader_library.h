#pragma once
#include "shader_abi.h"
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace nfsps::native {
struct NativeShader {
  uint32_t stage = 0;  
  uint64_t container_hash = 0, program_hash = 0, spirv_hash = 0;
  uint32_t container_offset = 0, container_bytes = 0;
  uint32_t program_offset = 0, program_bytes = 0;
  bool stores_full_color0_on_return = false;
  bool has_texture_lod_bias = false;
  std::vector<uint32_t> spirv;
};
struct NativeShaderPair { uint64_t vertex, pixel; };
struct NativeVertexInput { uint32_t location, components; bool integer, signed_value; };

 

class ShaderLibrary {
 public:
  static constexpr size_t kFileLimit = 16 * 1024 * 1024;
  bool Load(std::span<const uint8_t> bytes, std::string& error,
            uint64_t expected_abi = kShaderAbiTag);
  bool LoadFile(const std::filesystem::path& path, std::string& error,
                uint64_t expected_abi = kShaderAbiTag);
  const NativeShader* FindContainer(uint32_t stage, uint64_t hash) const;
  const NativeShader* FindUnambiguousProgram(uint32_t stage, uint64_t hash) const;
  std::span<const NativeShader> entries() const { return entries_; }
  std::span<const NativeShaderPair> pairs() const { return pairs_; }
  bool VertexInputs(const NativeShader& shader, std::vector<NativeVertexInput>& inputs,
                    std::string& error) const;
  std::span<const uint8_t> Container(const NativeShader& shader) const;
 private:
  std::vector<uint8_t> data_;
  std::vector<NativeShader> entries_;
  std::vector<NativeShaderPair> pairs_;
};
}
