// //////////////////////////////////////////////////////////
// sha256.h
// Copyright (c) 2014,2015 Stephan Brumme. All rights reserved.
// see http://create.stephan-brumme.com/disclaimer.html
//
// Altered for use in Xenia. Licensed under zlib license when acquired.

#pragma once

#include <cstdint>
#include <string>

namespace sha256 {

 
 











class SHA256 {
 public:
   
  enum { BlockSize = 512 / 8, HashBytes = 32 };

   
  SHA256();

   
  std::string operator()(const void* data, size_t numBytes);
   
  std::string operator()(const std::string& text);

   
  void add(const void* data, size_t numBytes);

   
  std::string getHash();
   
  void getHash(unsigned char buffer[HashBytes]);

  uint8_t* getBuffer() { return m_buffer; }
  uint32_t* getHashValues() { return m_hash; }

  size_t getTotalSize() const { return m_numBytes + m_bufferSize; }
  void setTotalSize(size_t size) {
    m_bufferSize = size & (BlockSize - 1);
    m_numBytes = size & ~(BlockSize - 1);
  }

   
  void reset();

 private:
   
  void processBlock(const void* data);
   
  void processBuffer();

   
  uint64_t m_numBytes;
   
  size_t m_bufferSize;
   
  uint8_t m_buffer[BlockSize];

  enum { HashValues = HashBytes / 4 };
   
  uint32_t m_hash[HashValues];
};

};   