#pragma once
#include "capture_stream.h"
#include <vector>
namespace nfsps::native {
struct OriginalShader {
  uint32_t stage = 0, guest = 0, metadata = 0, microcode = 0;
  std::vector<uint8_t> bytes;
};
OriginalShader PrepareOriginalShader(uint8_t* base, uint32_t guest, uint32_t stage);
void RememberOriginalShader(uint8_t* base, uint32_t object, OriginalShader candidate);
void AppendOriginalShaders(CaptureStream& stream);
struct PatchedShaderIdentity {
  uint64_t container_hash = 0;
  uint32_t variant = 0;
};
 
void EnablePatchedShaderTracking(bool enabled);
bool PatchedShaderTrackingEnabled();
void RememberPatchedVertexShader(uint8_t* base, uint32_t object,
                                uint32_t destination, uint32_t variant);
void RefreshPatchedVertexShader(uint8_t* base, uint32_t destination, uint32_t descriptor);
bool FindPatchedVertexShader(uint64_t program_hash, uint32_t program_bytes,
                            PatchedShaderIdentity& identity);
 
uint64_t ShaderTablesGeneration();
bool FindOriginalProgram(uint32_t stage,uint32_t physical_address,uint64_t program_hash,
                         uint32_t program_bytes,PatchedShaderIdentity& identity);
}
