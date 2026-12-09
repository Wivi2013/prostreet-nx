/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2020 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 *
 * @modified    Tom Clay, 2026 - Adapted for ReXGlue runtime
 */

#include <rex/filesystem/devices/host_path_entry.h>

#include <algorithm>
#include <atomic>
#include <chrono>

#include <rex/filesystem.h>
#include <rex/filesystem/devices/host_path_device.h>
#include <rex/logging.h>
#include <rex/math.h>
#include <rex/string/utf8.h>

namespace rex::filesystem {

namespace {
 

std::atomic<uint64_t> g_misses_en_seco{0};
std::atomic<uint64_t> g_stats_en_sd{0};
std::atomic<uint64_t> g_barridos_en_sd{0};
std::atomic<uint64_t> g_entradas_en_arbol{0};
}   

EstadisticasRutas LeerEstadisticasRutas() {
  EstadisticasRutas e;
  e.misses_en_seco = g_misses_en_seco.load(std::memory_order_relaxed);
  e.stats_en_sd = g_stats_en_sd.load(std::memory_order_relaxed);
  e.barridos_en_sd = g_barridos_en_sd.load(std::memory_order_relaxed);
  e.entradas_en_arbol = g_entradas_en_arbol.load(std::memory_order_relaxed);
  return e;
}

HostPathDevice::HostPathDevice(const std::string_view mount_path,
                               const std::filesystem::path& host_path, bool read_only,
                               bool allow_share_delete)
    : Device(mount_path),
      name_("STFS"),
      host_path_(host_path),
      read_only_(read_only),
      allow_share_delete_(allow_share_delete) {}

HostPathDevice::~HostPathDevice() = default;

bool HostPathDevice::Initialize() {
  if (!std::filesystem::exists(host_path_)) {
    if (!read_only_) {
       
      std::filesystem::create_directories(host_path_);
    } else {
      REXFS_ERROR("Host path does not exist");
      return false;
    }
  }

  auto root_entry = new HostPathEntry(this, nullptr, "", host_path_);
  root_entry->attributes_ = kFileAttributeDirectory;
  root_entry_ = std::unique_ptr<Entry>(root_entry);

   





  const auto antes = std::chrono::steady_clock::now();
  const uint64_t entradas_antes = g_entradas_en_arbol.load(std::memory_order_relaxed);
  PopulateEntry(root_entry);
  const double ms =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - antes).count();
  REXFS_INFO("[io] montado '{}' en {}: {} entradas en {:.1f} ms ({})",
             rex::path_to_utf8(host_path_), mount_path_,
             g_entradas_en_arbol.load(std::memory_order_relaxed) - entradas_antes, ms,
             read_only_ ? "solo lectura" : "escritura");

  return true;
}

void HostPathDevice::Dump(string::StringBuffer* string_buffer) {
  auto global_lock = global_critical_region_.Acquire();
  root_entry_->Dump(string_buffer, 0);
}

 

























Entry* HostPathDevice::ResolvePath(const std::string_view path) {
   


  auto* resolved = root_entry_->ResolvePath(path);
  if (resolved) {
    return resolved;
  }

   

  auto* current_entry = static_cast<HostPathEntry*>(root_entry_.get());
  for (const auto& part : rex::string::utf8_split_path(path)) {
    if (part.empty()) {
      continue;
    }

    auto* child = current_entry->GetChild(part);
    if (!child) {
       
      if (read_only_ && current_entry->children_complete()) {
        g_misses_en_seco.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
      }

       


      const auto exact_path = current_entry->host_path() / rex::to_path(part);
      rex::filesystem::FileInfo exact_info;
      g_stats_en_sd.fetch_add(1, std::memory_order_relaxed);
      if (rex::filesystem::GetInfo(exact_path, &exact_info)) {
        auto* exact_child = HostPathEntry::Create(this, current_entry, exact_path, exact_info);
        if (!exact_child) {
          return nullptr;
        }
        current_entry->children_.push_back(std::unique_ptr<Entry>(exact_child));
        current_entry = static_cast<HostPathEntry*>(exact_child);
        continue;
      }

       





      g_barridos_en_sd.fetch_add(1, std::memory_order_relaxed);
      auto child_infos = rex::filesystem::ListFiles(current_entry->host_path());
      auto match = std::find_if(child_infos.begin(), child_infos.end(), [&](const auto& info) {
        return rex::string::utf8_equal_case(rex::path_to_utf8(info.name), part);
      });
      if (match == child_infos.end()) {
        return nullptr;
      }

      auto new_child = HostPathEntry::Create(this, current_entry,
                                             current_entry->host_path() / match->name, *match);
      if (!new_child) {
        return nullptr;
      }
      child = new_child;
      current_entry->children_.push_back(std::unique_ptr<Entry>(new_child));
    }

    current_entry = static_cast<HostPathEntry*>(child);
  }

  return current_entry;
}

void HostPathDevice::PopulateEntry(HostPathEntry* parent_entry) {
  auto child_infos = rex::filesystem::ListFiles(parent_entry->host_path());
  for (auto& child_info : child_infos) {
    auto child = HostPathEntry::Create(this, parent_entry,
                                       parent_entry->host_path() / child_info.name, child_info);
    parent_entry->children_.push_back(std::unique_ptr<Entry>(child));
    g_entradas_en_arbol.fetch_add(1, std::memory_order_relaxed);

    if (child_info.type == rex::filesystem::FileInfo::Type::kDirectory) {
      PopulateEntry(child);
    }
  }
   








  if (!parent_entry->children_.empty()) {
    parent_entry->children_complete_ = true;
  }
}

}   
