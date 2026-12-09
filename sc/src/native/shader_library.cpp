#include "shader_library.h"
#include <algorithm>
#include <bit>
#include <cstring>
#include <fstream>
#include <limits>
#include <set>
#include <unordered_map>
#define XXH_INLINE_ALL
#include <xxhash.h>

namespace nfsps::native {
namespace {
uint32_t LE(const uint8_t* p) { uint32_t v; std::memcpy(&v,p,4); return v; }
uint64_t LE64(const uint8_t* p) { uint64_t v; std::memcpy(&v,p,8); return v; }
uint32_t BE(const uint8_t* p) { return uint32_t(p[0])<<24 | uint32_t(p[1])<<16 | uint32_t(p[2])<<8 | p[3]; }
bool Within(size_t offset, size_t length, size_t total) {
  return offset <= total && length <= total-offset;
}

 

bool StoresFullColor0OnReturn(std::span<const uint32_t> words) {
  std::vector<uint32_t> color_locations, vectors, output_pointers;
  uint32_t entry=0, color=0;
  bool in_entry=false, stored=false, saw_return=false;
  for(size_t at=5;at<words.size();) {
    const uint32_t length=words[at]>>16;
    const auto args=words.subspan(at+1,length-1);
    const uint32_t op=words[at]&65535;
    at+=length;
    switch(op) {
      case 15:   
        entry=args[1];
        break;
      case 23:   
        if(args.size()==3&&args[2]==4)vectors.push_back(args[0]);
        break;
      case 32:   
        if(args.size()==3&&args[1]==3&&std::ranges::find(vectors,args[2])!=vectors.end())
          output_pointers.push_back(args[0]);
        break;
      case 59:   
        if(args.size()>=3&&args[2]==3&&std::ranges::find(color_locations,args[1])!=color_locations.end()) {
          if(color||std::ranges::find(output_pointers,args[0])==output_pointers.end())return false;
          color=args[1];
        }
        break;
      case 71:   
        if(args.size()==3&&args[1]==30&&args[2]==0)color_locations.push_back(args[0]);
        if(args.size()==3&&args[1]==11&&args[2]==20)return false;
        break;
      case 72:   
        if(args.size()==4&&args[2]==11&&args[3]==20)return false;
        break;
      case 54:   
        in_entry=args.size()>=2&&args[1]==entry;
        break;
      case 56:   
        in_entry=false;
        break;
      case 248:   
        stored=false;
        break;
      case 62:   
        if(in_entry&&args.size()>=2&&args[0]==color)stored=true;
        break;
      case 253:   
        if(in_entry) {
          if(!stored)return false;
          saw_return=true;
        }
        break;
      case 4416:   
      case 5380:   
        return false;
    }
  }
  return color!=0&&saw_return;
}
}

bool ShaderLibrary::Load(std::span<const uint8_t> bytes, std::string& error, uint64_t expected_abi) {
  static_assert(std::endian::native == std::endian::little);
  auto fail=[&](const char* message){error=message;return false;};
  if (bytes.size()<64 || bytes.size()>kFileLimit) return fail("shader bundle size out of bounds");
  const auto* h=bytes.data();
  if (std::memcmp(h,"NPSSPV01",8) || LE(h+8)!=1 || LE(h+12)!=0x45410822)
    return fail("shader bundle magic/version/title mismatch");
  const uint32_t count=LE(h+16), stride=LE(h+20), table=LE(h+24), payload=LE(h+28);
  const uint32_t flags=LE(h+40), pair_count=LE(h+52), pair_offset=LE(h+56), pair_bytes=LE(h+60);
  if (!count || count>4096 || stride!=64 || table!=64 ||
      LE(h+32)!=bytes.size())
    return fail("shader bundle table layout invalid");
  if (LE(h+36)!=1 || (flags!=1&&flags!=3) || LE64(h+44)!=expected_abi)
    return fail("shader bundle ABI mismatch");
  if(flags==1) {
    if(pair_count||pair_offset||pair_bytes||payload!=64+size_t(count)*64)
      return fail("shader bundle legacy layout invalid");
  } else if(!pair_count||pair_count>4096||pair_offset!=64+size_t(count)*64||
            pair_bytes!=size_t(pair_count)*16||payload!=pair_offset+size_t(pair_bytes))
    return fail("shader pair table invalid");
  if (payload>bytes.size()) return fail("shader bundle table truncated");
  std::vector<NativeShader> entries;
  entries.reserve(count);
  std::set<std::pair<uint32_t,uint64_t>> identities;
  size_t next=payload, total_spirv=0;
  for (uint32_t i=0;i<count;++i) {
    const auto* p=h+table+size_t(i)*64;
    NativeShader shader;
    shader.stage=LE(p); shader.container_offset=LE(p+4); shader.container_bytes=LE(p+8);
    const uint32_t spirv_offset=LE(p+12), spirv_bytes=LE(p+16);
    shader.program_offset=LE(p+20);shader.program_bytes=LE(p+24);
    shader.container_hash=LE64(p+32);shader.program_hash=LE64(p+40);shader.spirv_hash=LE64(p+48);
    if (shader.stage>1 || LE(p+28) || LE64(p+56) ||
        !identities.emplace(shader.stage,shader.container_hash).second)
      return fail("shader bundle stage/reserved/duplicate identity invalid");
    if (shader.container_offset!=next || (next&15) || shader.container_bytes<36 ||
        shader.container_bytes>65536 || !Within(next,shader.container_bytes,bytes.size()))
      return fail("shader container range invalid");
    const auto* container=h+next;
    const uint32_t tag=BE(container), metadata=BE(container+4), physical=BE(container+8);
    if ((tag&~0x21u)!=0x102A1100 || (tag&1)!=(shader.stage==0 ? 1u:0u) || metadata<36 ||
        uint64_t(metadata)+physical!=shader.container_bytes ||
        XXH3_64bits(container,shader.container_bytes)!=shader.container_hash)
      return fail("shader container header/hash invalid");
    const uint32_t description=BE(container+24);
    if (!Within(description,24,metadata)) return fail("shader program description outside metadata");
    const uint32_t code=BE(container+description), code_bytes=BE(container+description+4);
    if (!code_bytes || code_bytes%12 || !Within(code,code_bytes,physical) ||
        uint64_t(metadata)+code!=shader.program_offset || code_bytes!=shader.program_bytes ||
        XXH3_64bits(container+shader.program_offset,shader.program_bytes)!=shader.program_hash)
      return fail("shader program slice/hash mismatch");
    next=(next+shader.container_bytes+15)&~size_t(15);
    if (spirv_offset!=next || !spirv_bytes || spirv_bytes%4 || spirv_bytes>1024*1024 ||
        !Within(next,spirv_bytes,bytes.size())) return fail("SPIR-V range invalid");
    const auto* spirv=h+next;
    if (spirv_bytes<20 || LE(spirv)!=0x07230203 || LE(spirv+16)!=0 ||
        XXH3_64bits(spirv,spirv_bytes)!=shader.spirv_hash)
      return fail("SPIR-V header/hash invalid");
    uint32_t entry_points=0;
    for(size_t word=5;word<spirv_bytes/4;) {
      const uint32_t instruction=LE(spirv+word*4), words=instruction>>16;
      if(!words || words>spirv_bytes/4-word) return fail("SPIR-V instruction bounds invalid");
      if((instruction&65535)==15) {  
        if(words<5 || LE(spirv+(word+1)*4)!=(shader.stage==0 ? 0u:4u) ||
            std::memcmp(spirv+(word+3)*4,"main\0",5))
          return fail("SPIR-V entry point/stage mismatch");
        ++entry_points;
      }
       

      if(shader.stage==1 && (instruction&65535)==87 && words>=7 &&
         (LE(spirv+(word+5)*4)&1)) shader.has_texture_lod_bias=true;
      word+=words;
    }
    if(entry_points!=1) return fail("SPIR-V must contain one main entry point");
    total_spirv+=spirv_bytes;
    if (total_spirv>8*1024*1024) return fail("SPIR-V memory budget exceeded");
    shader.spirv.resize(spirv_bytes/4);
    std::memcpy(shader.spirv.data(),spirv,spirv_bytes);
    if(shader.stage==1)shader.stores_full_color0_on_return=StoresFullColor0OnReturn(shader.spirv);
    next=(next+spirv_bytes+15)&~size_t(15);
    entries.push_back(std::move(shader));
  }
  if (next!=bytes.size()) return fail("shader bundle trailing or missing data");
  std::vector<NativeShaderPair> pairs;
  std::set<std::pair<uint64_t,uint64_t>> unique_pairs;
  for(uint32_t i=0;i<pair_count;++i) {
    const auto* p=h+pair_offset+size_t(i)*16;
    NativeShaderPair pair{LE64(p),LE64(p+8)};
    if(!identities.contains({0,pair.vertex}) || !identities.contains({1,pair.pixel}) ||
        !unique_pairs.emplace(pair.vertex,pair.pixel).second)
      return fail("shader pair missing program or duplicated");
    pairs.push_back(pair);
  }
  std::vector<uint8_t> data(bytes.begin(),bytes.end());
  data_=std::move(data);entries_=std::move(entries);pairs_=std::move(pairs);error.clear();return true;
}

bool ShaderLibrary::LoadFile(const std::filesystem::path& path, std::string& error, uint64_t expected_abi) {
  std::ifstream file(path,std::ios::binary|std::ios::ate);
  if(!file){error="shader bundle cannot be opened";return false;}
  const auto size=file.tellg();
  if(size<0 || uint64_t(size)>kFileLimit){error="shader bundle file too large";return false;}
  std::vector<uint8_t> bytes(static_cast<size_t>(size));file.seekg(0);
  if(!file.read(reinterpret_cast<char*>(bytes.data()),size)){error="shader bundle short read";return false;}
  return Load(bytes,error,expected_abi);
}
const NativeShader* ShaderLibrary::FindContainer(uint32_t stage,uint64_t hash)const {
  for(const auto& shader:entries_)if(shader.stage==stage&&shader.container_hash==hash)return &shader;
  return nullptr;
}
const NativeShader* ShaderLibrary::FindUnambiguousProgram(uint32_t stage,uint64_t hash)const {
  const NativeShader* found=nullptr;
  for(const auto& shader:entries_) {
    if(shader.stage!=stage||shader.program_hash!=hash)continue;
    if(found && (found->spirv_hash!=shader.spirv_hash||found->spirv!=shader.spirv)) return nullptr;
    found=&shader;
  }
  return found;
}
std::span<const uint8_t> ShaderLibrary::Container(const NativeShader& shader)const {
  if(!Within(shader.container_offset,shader.container_bytes,data_.size()))return {};
  return {data_.data()+shader.container_offset,shader.container_bytes};
}
bool ShaderLibrary::VertexInputs(const NativeShader& shader,
    std::vector<NativeVertexInput>& inputs,std::string& error)const {
  if(shader.stage!=0){error="vertex reflection requested for pixel shader";return false;}
  struct Type { uint32_t opcode, a, b; };
  std::unordered_map<uint32_t,Type> types;
  std::unordered_map<uint32_t,uint32_t> pointers,locations,variables;
  const auto& code=shader.spirv;
  for(size_t pos=5;pos<code.size();) {
    const auto word=code[pos],count=word>>16,op=word&65535;
    if(!count||count>code.size()-pos){error="invalid vertex SPIR-V";return false;}
    const auto* w=code.data()+pos+1;
    if(op==21&&count==4)types[w[0]]={op,w[1],w[2]};
    else if(op==22&&count==3)types[w[0]]={op,w[1],0};
    else if(op==23&&count==4)types[w[0]]={op,w[1],w[2]};
    else if(op==32&&count==4)pointers[w[0]]=w[2];
    else if(op==59&&count>=4&&w[2]==1)variables[w[1]]=w[0];
    else if(op==71&&count==4&&w[1]==30)locations[w[0]]=w[2];
    pos+=count;
  }
  std::vector<NativeVertexInput> result;
  std::set<uint32_t> seen;
  for(const auto& [variable,pointer]:variables) {
    auto location=locations.find(variable);
    if(location==locations.end())continue;  
    auto pointee=pointers.find(pointer);
    if(pointee==pointers.end()||!types.contains(pointee->second)){error="vertex pointer type missing";return false;}
    auto type=types.at(pointee->second);uint32_t components=1;
    if(type.opcode==23) {
      components=type.b;
      if(!types.contains(type.a)){error="vertex scalar type missing";return false;}
      type=types.at(type.a);
    }
    if((type.opcode!=21&&type.opcode!=22)||type.a!=32||!components||components>4||
        location->second>=16||!seen.insert(location->second).second) {
      error="unsupported native vertex input type/location";return false;
    }
    result.push_back({location->second,components,type.opcode==21,type.b!=0});
  }
  std::sort(result.begin(),result.end(),[](const auto& a,const auto& b){return a.location<b.location;});
  inputs=std::move(result);error.clear();return true;
}
}
