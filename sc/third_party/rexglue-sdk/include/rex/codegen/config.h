/**
 * @file        rexcodegen/internal/config.h
 * @brief       Recompiler configuration types
 *
 * @copyright   Copyright (c) 2026 Tom Clay <tomc@tctechstuff.com>
 *              All rights reserved.
 *
 * @license     BSD 3-Clause License
 *              See LICENSE file in the project root for full license text.
 */

#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <toml++/toml.hpp>

#include <rex/codegen/function_graph.h>   

namespace rex::codegen {

struct MidAsmHook {
  std::string name;
  std::vector<std::string> registers;

  bool ret = false;
  bool returnOnTrue = false;
  bool returnOnFalse = false;

  uint32_t jumpAddress = 0;
  uint32_t jumpAddressOnTrue = 0;
  uint32_t jumpAddressOnFalse = 0;

  bool afterInstruction = false;
};

 

struct FunctionConfig {
  uint32_t size = 0;     
  uint32_t end = 0;      
  std::string name;      
  uint32_t parent = 0;   

   


  bool shareRegisters = false;

   
  uint32_t getSize(uint32_t address) const {
    return size ? size : (end > address ? end - address : 0);
  }
   
  bool isChunk() const { return parent != 0; }
};

 
struct SectionInfo {
  std::string name;
  uint64_t address = 0;
  uint64_t size = 0;
  std::string flags;   
};

 
struct FunctionEntry {
  uint64_t address = 0;
  uint64_t size = 0;
  std::string name;   
};

struct RecompilerConfig {
   
  std::string projectName = "rex";   
  std::string filePath;              
  std::string outDirectoryPath;      
  std::string templateDir;           

   

  std::vector<std::string> loadedFiles;

   
  bool skipLr = false;
  bool ctrAsLocalVariable = false;
  bool xerAsLocalVariable = false;
  bool reservedRegisterAsLocalVariable = false;
  bool skipMsr = false;
  bool crRegistersAsLocalVariables = false;
  bool nonArgumentRegistersAsLocalVariables = false;
  bool nonVolatileRegistersAsLocalVariables = false;
  bool generateExceptionHandlers = false;   

   
  uint32_t maxJumpExtension = 65536;   
  uint32_t dataRegionThreshold = 16;   
  uint32_t largeFunctionThreshold = 1048576;   

   

  std::optional<bool> isDll;

   
  std::unordered_map<uint32_t, FunctionConfig> functions;   
  std::unordered_map<uint32_t, JumpTable> switchTables;
  std::unordered_map<uint32_t, MidAsmHook> midAsmHooks;
  uint32_t longJmpAddress = 0;
  uint32_t setJmpAddress = 0;

   


  std::unordered_map<std::string, uint32_t> rexcrtFunctions;

   
  std::unordered_map<uint32_t, uint32_t> invalidInstructionHints;   
  std::unordered_set<uint32_t>
      knownIndirectCallHints;   
  std::vector<uint32_t> exceptionHandlerFuncHints;   

   











  bool Load(const std::string_view& configFilePath);

   




  bool LoadFromTable(const toml::table& tbl, const std::filesystem::path& base_dir);

   
  struct ValidationResult {
    bool valid = true;                   
    std::vector<std::string> warnings;   
    std::vector<std::string> errors;     

    explicit operator bool() const { return valid; }
  };

   




  ValidationResult Validate() const;
};

}   
