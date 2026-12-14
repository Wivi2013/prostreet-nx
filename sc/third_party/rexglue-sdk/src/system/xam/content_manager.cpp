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

#include <array>
#include <cstring>
#include <queue>
#include <string>

#include <fmt/format.h>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/filesystem/devices/host_path_device.h>
#include <rex/filesystem/devices/stfs_container_device.h>
#include <rex/logging.h>
#include <rex/string.h>
#include <rex/string/utf8.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xam/content_device.h>
#include <rex/system/xam/content_manager.h>
#include <rex/system/xfile.h>
#include <rex/system/xobject.h>

 















REXCVAR_DEFINE_STRING(content_backup_root, "", "Kernel",
                      "Carpeta donde dejar una copia de cada guardado, con una subcarpeta por perfil. "
                      "Vacia = no se copia nada");
REXCVAR_DEFINE_STRING(dlc_root, "", "Kernel",
                      "Folder with original Xbox 360 DLC package files (LIVE/PIRS), mounted "
                      "read-only without extracting. Empty = the app default (ProStreet: the DLC "
                      "folder next to the NRO); a missing folder disables it");

namespace rex {
namespace system {
namespace xam {

static const char* kThumbnailFileName = "__thumbnail.png";

static const char* kGameUserContentDirName = "profile";

static const char* kGameContentHeaderDirName = "Headers";

static int content_device_id_ = 0;

namespace {

 
std::string NombreSeguro(const std::string_view original) {
  std::string limpio;
  for (const char c : original) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (u < 0x20 || u == 0x7F) {
      continue;
    }
     
    if (c == '/' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' ||
        c == '|' || u == 0x5C) {
      continue;
    }
    limpio.push_back(c);
  }
  while (!limpio.empty() && (limpio.back() == ' ' || limpio.back() == '.')) {
    limpio.pop_back();
  }
  return limpio.empty() ? std::string("sin_nombre") : limpio;
}

 
std::string QueHayDentro(const std::filesystem::path& carpeta) {
  std::string texto;
  uint64_t total = 0;
  uint32_t cuantos = 0;
  for (const auto& f : rex::filesystem::ListFiles(carpeta)) {
    if (f.type != rex::filesystem::FileInfo::Type::kFile) {
      continue;
    }
    if (!texto.empty()) {
      texto += ", ";
    }
    texto += fmt::format("{} ({} B)", rex::path_to_utf8(f.name), f.total_size);
    total += f.total_size;
    ++cuantos;
  }
  if (cuantos == 0) {
    return "VACIO";
  }
  return fmt::format("{} fichero(s), {} B: {}", cuantos, total, texto);
}

bool CopiarFichero(const std::filesystem::path& origen, const std::filesystem::path& destino) {
  FILE* entrada = rex::filesystem::OpenFile(origen, "rb");
  if (!entrada) {
    return false;
  }
  FILE* salida = rex::filesystem::OpenFile(destino, "wb");
  if (!salida) {
    fclose(entrada);
    return false;
  }
  std::vector<uint8_t> bufer(64 * 1024);
  bool bien = true;
  while (true) {
    const size_t leidos = fread(bufer.data(), 1, bufer.size(), entrada);
    if (leidos == 0) {
      break;
    }
    if (fwrite(bufer.data(), 1, leidos, salida) != leidos) {
      bien = false;
      break;
    }
  }
  if (ferror(entrada)) {
    bien = false;
  }
  fclose(entrada);
  if (fclose(salida) != 0) {
    bien = false;
  }
  return bien;
}

 
bool CopiarCarpeta(const std::filesystem::path& origen, const std::filesystem::path& destino,
                   uint32_t& ficheros) {
  std::error_code ec;
  std::filesystem::create_directories(destino, ec);
  bool bien = true;
  for (const auto& f : rex::filesystem::ListFiles(origen)) {
    if (f.type == rex::filesystem::FileInfo::Type::kDirectory) {
      bien = CopiarCarpeta(origen / f.name, destino / f.name, ficheros) && bien;
      continue;
    }
    if (CopiarFichero(origen / f.name, destino / f.name)) {
      ++ficheros;
    } else {
      bien = false;
    }
  }
  return bien;
}

 
void CopiaParaElUsuario(const std::string_view nombre, const std::filesystem::path& origen) {
  const std::string raiz = REXCVAR_GET(content_backup_root);
  if (raiz.empty()) {
    return;
  }
  const std::string perfil = NombreSeguro(nombre);
  const std::filesystem::path base = std::filesystem::path(raiz) / perfil;
  const std::filesystem::path actual = base / "actual";
  const std::filesystem::path anterior = base / "anterior";

  std::error_code ec;
  if (std::filesystem::exists(actual, ec)) {
    std::filesystem::remove_all(anterior, ec);
    ec.clear();
    std::filesystem::rename(actual, anterior, ec);
    if (ec) {
       
      uint32_t n = 0;
      CopiarCarpeta(actual, anterior, n);
      std::filesystem::remove_all(actual, ec);
      ec.clear();
    }
  }

  uint32_t ficheros = 0;
  const bool bien = CopiarCarpeta(origen, actual, ficheros);
  if (bien) {
    REXSYS_INFO("[guardado] copia de «{}»: {} fichero(s) en {}", perfil, ficheros,
                rex::path_to_utf8(actual));
  } else {
    REXSYS_WARN("[guardado] la copia de «{}» ha fallado a medias ({} fichero(s) en {})", perfil,
                ficheros, rex::path_to_utf8(actual));
  }
}

}   

ContentPackage::ContentPackage(KernelState* kernel_state, const std::string_view root_name,
                               const XCONTENT_AGGREGATE_DATA& data,
                               const std::filesystem::path& package_path)
    : kernel_state_(kernel_state), root_name_(root_name), package_path_(package_path), license_(0) {
  device_path_ = fmt::format("\\Device\\Content\\{0}\\", ++content_device_id_);
  content_data_ = data;

  auto fs = kernel_state_->file_system();
  auto device = std::make_unique<rex::filesystem::HostPathDevice>(device_path_, package_path, false,
                                                                   true);
  device->Initialize();
  fs->RegisterDevice(std::move(device));
  fs->RegisterSymbolicLink(root_name_ + ":", device_path_);
}

ContentPackage::ContentPackage(KernelState* kernel_state, const std::string_view root_name,
                               const XCONTENT_AGGREGATE_DATA& data,
                               const std::filesystem::path& stfs_file, uint32_t license)
    : kernel_state_(kernel_state),
      root_name_(root_name),
      package_path_(stfs_file),
      license_(license),
      stfs_file_(true) {
  device_path_ = fmt::format("\\Device\\Content\\{0}\\", ++content_device_id_);
  content_data_ = data;

  auto device = std::make_unique<rex::filesystem::StfsContainerDevice>(device_path_, stfs_file);
  mounted_ = device->Initialize();
  if (!mounted_) {
    REXSYS_WARN("[dlc] could not mount {}", rex::path_to_utf8(stfs_file));
    return;
  }
  auto fs = kernel_state_->file_system();
  fs->RegisterDevice(std::move(device));
  fs->RegisterSymbolicLink(root_name_ + ":", device_path_);
}

ContentPackage::~ContentPackage() {
  if (!mounted_) {
    return;
  }
  auto fs = kernel_state_->file_system();
  fs->UnregisterSymbolicLink(root_name_ + ":");
  fs->UnregisterDevice(device_path_);
}

void ContentPackage::LoadPackageLicenseMask(const std::filesystem::path header_path) {
  if (!std::filesystem::exists(header_path)) {
    return;
  }

  auto file = rex::filesystem::OpenFile(header_path, "rb");
  if (!file) {
    return;
  }

  auto file_size = std::filesystem::file_size(header_path);
  if (file_size < sizeof(XCONTENT_AGGREGATE_DATA) + sizeof(license_)) {
    fclose(file);
    return;
  }

  fseek(file, sizeof(XCONTENT_AGGREGATE_DATA), SEEK_SET);
  fread(&license_, 1, sizeof(license_), file);
  fclose(file);
}

ContentManager::ContentManager(KernelState* kernel_state, const std::filesystem::path& root_path)
    : kernel_state_(kernel_state), root_path_(root_path) {}

ContentManager::~ContentManager() = default;

const std::vector<ContentManager::DlcPackage>& ContentManager::DlcPackages() {
  std::call_once(dlc_scan_once_, [this] {
    const std::string cvar_root = REXCVAR_GET(dlc_root);
    const std::filesystem::path root = cvar_root.empty() ? dlc_root_ : rex::to_path(cvar_root);
    if (root.empty()) {
      return;
    }
    std::error_code ec;
    if (!std::filesystem::is_directory(root, ec)) {
      REXSYS_INFO("[dlc] no DLC folder at {}", rex::path_to_utf8(root));
      return;
    }

     
    std::vector<std::filesystem::path> candidates;
    for (const auto& f : rex::filesystem::ListFiles(root)) {
      if (f.type == rex::filesystem::FileInfo::Type::kFile) {
        if (f.total_size >= sizeof(rex::filesystem::StfsHeader)) {
          candidates.push_back(root / f.name);
        }
        continue;
      }
      for (const auto& g : rex::filesystem::ListFiles(root / f.name)) {
        if (g.type == rex::filesystem::FileInfo::Type::kFile &&
            g.total_size >= sizeof(rex::filesystem::StfsHeader)) {
          candidates.push_back(root / f.name / g.name);
        }
      }
    }

    for (const auto& path : candidates) {
      auto header = rex::filesystem::StfsContainerDevice::ReadPackageHeader(path);
      if (!header) {
        continue;   
      }
      const auto& meta = header->metadata;
      if (meta.content_type != XContentType::kMarketplaceContent) {
        REXSYS_INFO("[dlc] skipping {}: content type {:08X} is not DLC", rex::path_to_utf8(path),
                    uint32_t(meta.content_type.get()));
        continue;
      }
      const std::string file_name = rex::path_to_utf8(path.filename());

      DlcPackage pkg;
      pkg.path = path;
      pkg.data.device_id = static_cast<uint32_t>(DummyDeviceId::HDD);
      pkg.data.content_type = XContentType::kMarketplaceContent;
      pkg.data.xuid = 0;
      pkg.data.title_id = meta.execution_info.title_id;
       

      pkg.data.set_file_name(file_name);
      auto display = meta.display_name(rex::system::XLanguage::kEnglish);
      pkg.data.set_display_name(display.empty() ? rex::path_to_utf16(path.filename()) : display);
      for (const auto& lic : header->header.licenses) {
        if (lic.license_flags) {
          pkg.license |= lic.license_bits;
        }
      }

      const bool duplicate = std::any_of(
          dlc_packages_.cbegin(), dlc_packages_.cend(), [&pkg](const DlcPackage& other) {
            return other.data.title_id == pkg.data.title_id &&
                   other.data.file_name() == pkg.data.file_name();
          });
      if (duplicate) {
        REXSYS_WARN("[dlc] skipping {}: another package has the same name",
                    rex::path_to_utf8(path));
        continue;
      }
      REXSYS_INFO("[dlc] {:08X} «{}» license {:#x} from {}", uint32_t(pkg.data.title_id),
                  rex::string::to_utf8(pkg.data.display_name()), pkg.license,
                  rex::path_to_utf8(path));
      dlc_packages_.push_back(std::move(pkg));
    }
    REXSYS_INFO("[dlc] {} package(s) in {}", dlc_packages_.size(), rex::path_to_utf8(root));
  });
  return dlc_packages_;
}

const ContentManager::DlcPackage* ContentManager::FindDlcPackage(
    const XCONTENT_AGGREGATE_DATA& data) {
  if (data.content_type != XContentType::kMarketplaceContent) {
    return nullptr;
  }
  uint32_t title_id = data.title_id;
  if (title_id == kCurrentlyRunningTitleId) {
    title_id = kernel_state_->title_id();
  }
  const std::string file_name = data.file_name();
  for (const auto& pkg : DlcPackages()) {
    if (pkg.data.title_id == title_id && pkg.data.file_name() == file_name) {
      return &pkg;
    }
  }
  return nullptr;
}

std::filesystem::path ContentManager::ResolvePackageRoot(uint64_t xuid, XContentType content_type,
                                                         uint32_t title_id) {
  if (title_id == kCurrentlyRunningTitleId) {
    title_id = kernel_state_->title_id();
  }
  auto xuid_str = fmt::format("{:016X}", xuid);
  auto title_id_str = fmt::format("{:08X}", title_id);
  auto content_type_str = fmt::format("{:08X}", uint32_t(content_type));

   

  return root_path_ / xuid_str / title_id_str / content_type_str;
}

std::filesystem::path ContentManager::ResolvePackagePath(uint64_t xuid,
                                                         const XCONTENT_AGGREGATE_DATA& data) {
  uint64_t used_xuid = (data.xuid != uint64_t(-1) && data.xuid != 0) ? uint64_t(data.xuid) : xuid;

   
  if (data.content_type == XContentType::kMarketplaceContent) {
    used_xuid = 0;
  }

   

  auto package_root = ResolvePackageRoot(used_xuid, data.content_type, data.title_id);
  return package_root / rex::to_path(data.file_name());
}

std::filesystem::path ContentManager::ResolvePackageHeaderPath(const std::string_view file_name,
                                                               uint64_t xuid, uint32_t title_id,
                                                               XContentType content_type) const {
  if (title_id == kCurrentlyRunningTitleId) {
    title_id = kernel_state_->title_id();
  }

  if (content_type == XContentType::kMarketplaceContent) {
    xuid = 0;
  }

  auto xuid_str = fmt::format("{:016X}", xuid);
  auto title_id_str = fmt::format("{:08X}", title_id);
  auto content_type_str = fmt::format("{:08X}", uint32_t(content_type));
  std::string final_name = std::string(file_name) + ".header";

   

  return root_path_ / xuid_str / title_id_str / kGameContentHeaderDirName / content_type_str /
         final_name;
}

std::vector<XCONTENT_AGGREGATE_DATA> ContentManager::ListContent(uint32_t device_id, uint64_t xuid,
                                                                 XContentType content_type,
                                                                 uint32_t title_id) {
  std::vector<XCONTENT_AGGREGATE_DATA> result;

  if (title_id == kCurrentlyRunningTitleId) {
    title_id = kernel_state_->title_id();
  }

   

  auto package_root = ResolvePackageRoot(xuid, content_type, title_id);
  auto file_infos = rex::filesystem::ListFiles(package_root);
  for (const auto& file_info : file_infos) {
    if (file_info.type != rex::filesystem::FileInfo::Type::kDirectory) {
       
      continue;
    }

    XCONTENT_AGGREGATE_DATA content_data;
    if (XSUCCEEDED(ReadContentHeaderFile(rex::path_to_utf8(file_info.name), xuid, title_id,
                                         content_type, content_data))) {
      result.emplace_back(std::move(content_data));
    } else {
      content_data.device_id = device_id;
      content_data.content_type = content_type;
      content_data.set_display_name(rex::path_to_utf16(file_info.name));
      content_data.set_file_name(rex::path_to_utf8(file_info.name));
      content_data.title_id = title_id;
      content_data.xuid = xuid;
      result.emplace_back(std::move(content_data));
    }
  }

   

  if (content_type == XContentType::kMarketplaceContent && xuid == 0) {
    for (const auto& pkg : DlcPackages()) {
      if (pkg.data.title_id != title_id) {
        continue;
      }
      const std::string name = pkg.data.file_name();
      const bool extracted =
          std::any_of(result.cbegin(), result.cend(), [&name](const XCONTENT_AGGREGATE_DATA& d) {
            return d.file_name() == name;
          });
      if (!extracted) {
        XCONTENT_AGGREGATE_DATA content_data = pkg.data;
        content_data.device_id = device_id;
        result.emplace_back(std::move(content_data));
      }
    }
  }

   


  REXSYS_INFO("[guardado] listar tipo {:08X} en {}: {} entrada(s)", uint32_t(content_type),
              rex::path_to_utf8(package_root), result.size());
  for (const auto& entrada : result) {
    REXSYS_INFO("[guardado]   «{}» (mostrado como «{}»)", entrada.file_name(),
                rex::string::to_utf8(entrada.display_name()));
  }

  return result;
}

std::unique_ptr<ContentPackage> ContentManager::ResolvePackage(
    const std::string_view root_name, uint64_t xuid, const XCONTENT_AGGREGATE_DATA& data) {
  auto package_path = ResolvePackagePath(xuid, data);
  if (!std::filesystem::exists(package_path)) {
    if (const DlcPackage* dlc = FindDlcPackage(data)) {
      auto package =
          std::make_unique<ContentPackage>(kernel_state_, root_name, data, dlc->path, dlc->license);
      return package->mounted() ? std::move(package) : nullptr;
    }
    return nullptr;
  }
  auto package = std::make_unique<ContentPackage>(kernel_state_, root_name, data, package_path);
  return package;
}

bool ContentManager::ContentExists(uint64_t xuid, const XCONTENT_AGGREGATE_DATA& data) {
  auto path = ResolvePackagePath(xuid, data);
  return std::filesystem::exists(path) || FindDlcPackage(data) != nullptr;
}

X_RESULT ContentManager::WriteContentHeaderFile(uint64_t xuid, XCONTENT_AGGREGATE_DATA data,
                                                uint32_t license_mask) {
  if (data.title_id == uint32_t(-1)) {
    data.title_id = kernel_state_->title_id();
  }
  if (data.xuid == uint64_t(-1)) {
    data.xuid = xuid;
  }
  uint64_t used_xuid = (data.xuid != uint64_t(-1) && data.xuid != 0) ? uint64_t(data.xuid) : xuid;

  auto header_path =
      ResolvePackageHeaderPath(data.file_name(), used_xuid, data.title_id, data.content_type);
  auto parent_path = header_path.parent_path();

  if (!std::filesystem::exists(parent_path)) {
    if (!std::filesystem::create_directories(parent_path)) {
      return X_ERROR_ACCESS_DENIED;
    }
  }

  rex::filesystem::CreateEmptyFile(header_path);

  auto file = rex::filesystem::OpenFile(header_path, "wb");
  if (!file) {
    return X_ERROR_FILE_NOT_FOUND;
  }
  fwrite(&data, 1, sizeof(XCONTENT_AGGREGATE_DATA), file);
  if (license_mask != 0) {
    fwrite(&license_mask, 1, sizeof(license_mask), file);
  }
  const bool bien = fclose(file) == 0;
  REXSYS_INFO("[guardado] cabecera de «{}» {} en {}", data.file_name(),
              bien ? "escrita" : "FALLO al cerrarse", rex::path_to_utf8(header_path));
  return X_ERROR_SUCCESS;
}

X_RESULT ContentManager::ReadContentHeaderFile(const std::string_view file_name, uint64_t xuid,
                                               uint32_t title_id, XContentType content_type,
                                               XCONTENT_AGGREGATE_DATA& data) const {
  auto header_file_path = ResolvePackageHeaderPath(file_name, xuid, title_id, content_type);
  constexpr uint32_t header_size = sizeof(XCONTENT_AGGREGATE_DATA);

  if (!std::filesystem::exists(header_file_path)) {
    return X_ERROR_FILE_NOT_FOUND;
  }

  auto file = rex::filesystem::OpenFile(header_file_path, "rb");
  if (!file) {
    return X_ERROR_FILE_NOT_FOUND;
  }

  auto file_size = std::filesystem::file_size(header_file_path);
  if (file_size < header_size) {
    fclose(file);
    return X_ERROR_FILE_NOT_FOUND;
  }

  std::array<uint8_t, header_size> buffer;
  size_t result = fread(buffer.data(), 1, header_size, file);
  fclose(file);

  if (result != header_size) {
    return X_ERROR_FILE_NOT_FOUND;
  }

  std::memcpy(&data, buffer.data(), buffer.size());
  return X_ERROR_SUCCESS;
}

X_RESULT ContentManager::CreateContent(const std::string_view root_name, uint64_t xuid,
                                       const XCONTENT_AGGREGATE_DATA& data) {
  {
    auto global_lock = global_critical_region_.Acquire();
    if (open_packages_.count(string::string_key_case(root_name))) {
      return X_ERROR_ALREADY_EXISTS;
    }
  }

  auto package_path = ResolvePackagePath(xuid, data);
  REXSYS_INFO("[guardado] crear «{}» (raiz {}) en {}", data.file_name(), root_name,
              rex::path_to_utf8(package_path));
  if (std::filesystem::exists(package_path)) {
    REXSYS_WARN("[guardado] crear «{}»: ya existia, se devuelve ALREADY_EXISTS", data.file_name());
    return X_ERROR_ALREADY_EXISTS;
  }
  if (!std::filesystem::create_directories(package_path)) {
    REXSYS_ERROR("[guardado] crear «{}»: NO se ha podido crear {}", data.file_name(),
                 rex::path_to_utf8(package_path));
    return X_ERROR_ACCESS_DENIED;
  }
  auto package = ResolvePackage(root_name, xuid, data);
  assert_not_null(package);

  {
    auto global_lock = global_critical_region_.Acquire();
    if (open_packages_.count(string::string_key_case(root_name))) {
      return X_ERROR_ALREADY_EXISTS;
    }
    open_packages_.insert({string::string_key_case::create(root_name), package.release()});
  }
  return X_ERROR_SUCCESS;
}

X_RESULT ContentManager::OpenContent(const std::string_view root_name, uint64_t xuid,
                                     const XCONTENT_AGGREGATE_DATA& data,
                                     uint32_t& content_license) {
  {
    auto global_lock = global_critical_region_.Acquire();
    if (open_packages_.count(string::string_key_case(root_name))) {
      return X_ERROR_ALREADY_EXISTS;
    }
  }

  auto package_path = ResolvePackagePath(xuid, data);
  std::unique_ptr<ContentPackage> package;
  if (!std::filesystem::exists(package_path)) {
    const DlcPackage* dlc = FindDlcPackage(data);
    if (!dlc) {
      REXSYS_WARN("[guardado] abrir «{}»: no existe {}", data.file_name(),
                  rex::path_to_utf8(package_path));
      return X_ERROR_FILE_NOT_FOUND;
    }
    package = std::make_unique<ContentPackage>(kernel_state_, root_name, data, dlc->path,
                                               dlc->license);
    if (!package->mounted()) {
      return X_ERROR_FUNCTION_FAILED;
    }
    REXSYS_INFO("[dlc] open «{}» (root {}) from {}", data.file_name(), root_name,
                rex::path_to_utf8(dlc->path));
  } else {
     


    REXSYS_INFO("[guardado] abrir «{}» (raiz {}) en {} -> {}", data.file_name(), root_name,
                rex::path_to_utf8(package_path), QueHayDentro(package_path));
    package = ResolvePackage(root_name, xuid, data);
    assert_not_null(package);
    package->LoadPackageLicenseMask(ResolvePackageHeaderPath(
        data.file_name(), xuid, kernel_state_->title_id(), data.content_type));
  }
  content_license = package->GetPackageLicense();

  {
    auto global_lock = global_critical_region_.Acquire();
    if (open_packages_.count(string::string_key_case(root_name))) {
      return X_ERROR_ALREADY_EXISTS;
    }
    open_packages_.insert({string::string_key_case::create(root_name), package.release()});
  }
  return X_ERROR_SUCCESS;
}

X_RESULT ContentManager::CloseContent(const std::string_view root_name) {
  ContentPackage* package = nullptr;
  {
    auto global_lock = global_critical_region_.Acquire();
     
    auto it = open_packages_.find(string::string_key_case(root_name));
    if (it == open_packages_.end()) {
      return X_ERROR_FILE_NOT_FOUND;
    }
    package = DetachPackage(it);
  }
   
  const std::filesystem::path ruta = package->package_path();
  const std::string nombre = package->GetPackageContentData().file_name();
  const bool stfs_file = package->is_stfs_file();
  delete package;   

  if (stfs_file) {
     
    REXSYS_INFO("[dlc] close «{}» (root {})", nombre, root_name);
    return X_ERROR_SUCCESS;
  }
  REXSYS_INFO("[guardado] cerrar «{}» (raiz {}) en {} -> {}", nombre, root_name,
              rex::path_to_utf8(ruta), QueHayDentro(ruta));
  CopiaParaElUsuario(nombre, ruta);
  return X_ERROR_SUCCESS;
}

X_RESULT ContentManager::GetContentThumbnail(uint64_t xuid, const XCONTENT_AGGREGATE_DATA& data,
                                             std::vector<uint8_t>* buffer) {
  auto global_lock = global_critical_region_.Acquire();
  auto package_path = ResolvePackagePath(xuid, data);
  auto thumb_path = package_path / kThumbnailFileName;
  if (std::filesystem::exists(thumb_path)) {
    auto file = rex::filesystem::OpenFile(thumb_path, "rb");
    fseek(file, 0, SEEK_END);
    size_t file_len = ftell(file);
    fseek(file, 0, SEEK_SET);
    buffer->resize(file_len);
    fread(const_cast<uint8_t*>(buffer->data()), 1, buffer->size(), file);
    fclose(file);
    return X_ERROR_SUCCESS;
  } else {
    return X_ERROR_FILE_NOT_FOUND;
  }
}

X_RESULT ContentManager::SetContentThumbnail(uint64_t xuid, const XCONTENT_AGGREGATE_DATA& data,
                                             std::vector<uint8_t> buffer) {
  auto global_lock = global_critical_region_.Acquire();
  auto package_path = ResolvePackagePath(xuid, data);
  std::filesystem::create_directories(package_path);
  if (std::filesystem::exists(package_path)) {
    auto thumb_path = package_path / kThumbnailFileName;
    auto file = rex::filesystem::OpenFile(thumb_path, "wb");
    fwrite(buffer.data(), 1, buffer.size(), file);
    fclose(file);
    return X_ERROR_SUCCESS;
  } else {
    return X_ERROR_FILE_NOT_FOUND;
  }
}

X_RESULT ContentManager::DeleteContent(uint64_t xuid, const XCONTENT_AGGREGATE_DATA& data) {
  auto global_lock = global_critical_region_.Acquire();

  if (IsContentOpen(data)) {
     
    return X_ERROR_ACCESS_DENIED;
  }

  auto package_path = ResolvePackagePath(xuid, data);
  std::error_code ec;
  auto dir_removed = std::filesystem::remove_all(package_path, ec);
  if (ec) {
    return X_ERROR_ACCESS_DENIED;
  }

  uint64_t used_xuid = (data.xuid != uint64_t(-1) && data.xuid != 0) ? uint64_t(data.xuid) : xuid;
  auto header_path =
      ResolvePackageHeaderPath(data.file_name(), used_xuid, data.title_id, data.content_type);
  std::error_code ec2;
  bool header_removed = std::filesystem::remove(header_path, ec2);

  if (dir_removed > 0 || header_removed) {
    return X_ERROR_SUCCESS;
  }
  return X_ERROR_FILE_NOT_FOUND;
}

X_RESULT ContentManager::UnmountContent(uint64_t xuid, const XCONTENT_AGGREGATE_DATA& data) {
  ContentPackage* package = nullptr;
  {
    auto global_lock = global_critical_region_.Acquire();
    auto it = FindOpenPackageByData(data);
    if (it == open_packages_.end()) {
      return X_ERROR_FILE_NOT_FOUND;
    }
    package = DetachPackage(it);
  }
  delete package;
  return X_ERROR_SUCCESS;
}

X_RESULT ContentManager::UnmountAndDeleteContent(uint64_t xuid,
                                                 const XCONTENT_AGGREGATE_DATA& data) {
   
  ContentPackage* package = nullptr;
  {
    auto global_lock = global_critical_region_.Acquire();
    auto it = FindOpenPackageByData(data);
    if (it != open_packages_.end()) {
      package = DetachPackage(it);
    }
  }
  delete package;

   
  auto package_path = ResolvePackagePath(xuid, data);

  uint64_t used_xuid = (data.xuid != uint64_t(-1) && data.xuid != 0) ? uint64_t(data.xuid) : xuid;
  auto header_path =
      ResolvePackageHeaderPath(data.file_name(), used_xuid, data.title_id, data.content_type);

  std::error_code ec;
  auto dir_removed = std::filesystem::remove_all(package_path, ec);
  if (ec) {
    return X_ERROR_ACCESS_DENIED;
  }

  std::error_code ec2;
  bool header_removed = std::filesystem::remove(header_path, ec2);

  if (dir_removed > 0 || header_removed) {
    return X_ERROR_SUCCESS;
  }
  return X_ERROR_FILE_NOT_FOUND;
}

std::filesystem::path ContentManager::ResolveGameUserContentPath() {
  auto title_id = fmt::format("{:08X}", kernel_state_->title_id());
  auto user_name = rex::to_path(kernel_state_->user_profile()->name());

   

  return root_path_ / title_id / kGameUserContentDirName / user_name;
}

std::unordered_map<string::string_key_case, ContentPackage*,
                   string::string_key_case::Hash>::iterator
ContentManager::FindOpenPackageByData(const XCONTENT_AGGREGATE_DATA& data) {
   
  uint32_t query_title = data.title_id;
  if (query_title == kCurrentlyRunningTitleId) {
    query_title = kernel_state_->title_id();
  }

  for (auto it = open_packages_.begin(); it != open_packages_.end(); ++it) {
    const auto& pkg = it->second->GetPackageContentData();

    uint32_t pkg_title = pkg.title_id;
    if (pkg_title == kCurrentlyRunningTitleId) {
      pkg_title = kernel_state_->title_id();
    }

     

    if (data.content_type == pkg.content_type && data.file_name() == pkg.file_name() &&
        query_title == pkg_title) {
      return it;
    }
  }
  return open_packages_.end();
}

ContentPackage* ContentManager::DetachPackage(
    std::unordered_map<string::string_key_case, ContentPackage*,
                       string::string_key_case::Hash>::iterator it) {
  CloseOpenedFilesFromContent(it->first.view());
  ContentPackage* package = it->second;
  open_packages_.erase(it);
  return package;
}

bool ContentManager::IsContentOpen(const XCONTENT_AGGREGATE_DATA& data) const {
  return std::any_of(open_packages_.cbegin(), open_packages_.cend(), [&data](const auto& content) {
    return data == content.second->GetPackageContentData();
  });
}

std::filesystem::path ContentManager::GetOpenPackagePath(const std::string_view root_name) const {
  auto it = open_packages_.find(string::string_key_case(root_name));
  if (it == open_packages_.end()) {
    return {};
  }
  return it->second->package_path();
}

void ContentManager::CloseOpenedFilesFromContent(const std::string_view root_name) {
   

  const std::vector<object_ref<XFile>> all_files_handles =
      kernel_state_->object_table()->GetObjectsByType<XFile>(XObject::Type::File);

  std::string resolved_path = "";
  kernel_state_->file_system()->FindSymbolicLink(std::string(root_name) + ':', resolved_path);

  for (const object_ref<XFile>& file : all_files_handles) {
    std::string file_path = file->entry()->absolute_path();
    bool is_file_inside_content = rex::string::utf8_starts_with(file_path, resolved_path);

    if (is_file_inside_content) {
      file->ReleaseHandle();
    }
  }
}

static X_RESULT ExtractEntry(rex::filesystem::Entry* entry,
                             const std::filesystem::path& base_path) {
  auto dest_path = base_path / rex::to_path(rex::string::utf8_fix_path_separators(entry->path()));

  if (entry->attributes() & rex::filesystem::kFileAttributeDirectory) {
    std::error_code ec;
    std::filesystem::create_directories(dest_path, ec);
    if (ec) {
      return X_ERROR_ACCESS_DENIED;
    }
    return X_ERROR_SUCCESS;
  }

   
  std::error_code ec;
  std::filesystem::create_directories(dest_path.parent_path(), ec);

  rex::filesystem::File* in_file = nullptr;
  X_STATUS status = entry->Open(rex::filesystem::FileAccess::kFileReadData, &in_file);
  if (status != X_STATUS_SUCCESS) {
    return X_ERROR_ACCESS_DENIED;
  }

  auto out_file = rex::filesystem::OpenFile(dest_path, "wb");
  if (!out_file) {
    in_file->Destroy();
    return X_ERROR_ACCESS_DENIED;
  }

  constexpr size_t kBufferSize = 4 * 1024 * 1024;   
  auto buffer = std::make_unique<uint8_t[]>(kBufferSize);
  size_t remaining = entry->size();
  size_t offset = 0;

  while (remaining > 0) {
    size_t bytes_read = 0;
    size_t to_read = std::min(remaining, kBufferSize);
    in_file->ReadSync(std::span<uint8_t>(buffer.get(), to_read), offset, &bytes_read);
    if (bytes_read == 0) {
      break;
    }
    fwrite(buffer.get(), 1, bytes_read, out_file);
    offset += bytes_read;
    remaining -= bytes_read;
  }

  fclose(out_file);
  in_file->Destroy();
  return X_ERROR_SUCCESS;
}

X_RESULT ContentManager::InstallContent(const std::filesystem::path& package_path) {
  if (!std::filesystem::exists(package_path)) {
    return X_ERROR_FILE_NOT_FOUND;
  }

   
  auto device = std::make_unique<rex::filesystem::StfsContainerDevice>("", package_path);
  if (!device->Initialize()) {
    return X_ERROR_ACCESS_DENIED;
  }

   

  auto file_name = rex::path_to_utf8(package_path.filename());

  XCONTENT_AGGREGATE_DATA content_data;
  content_data.device_id = static_cast<uint32_t>(DummyDeviceId::HDD);
  content_data.content_type = XContentType::kMarketplaceContent;
  content_data.title_id = kernel_state_->title_id();
  content_data.xuid = 0;
  content_data.set_file_name(file_name);

   
  auto display_name = device->header().metadata.display_name(rex::system::XLanguage::kEnglish);
  if (!display_name.empty()) {
    content_data.set_display_name(display_name);
  } else {
    content_data.set_display_name(rex::path_to_utf16(package_path.filename()));
  }

  auto install_path = ResolvePackagePath(0, content_data);

   
  std::error_code ec;
  std::filesystem::create_directories(install_path, ec);
  if (ec) {
    return X_ERROR_ACCESS_DENIED;
  }

   
  auto* root = device->ResolvePath("");
  if (!root) {
    return X_ERROR_ACCESS_DENIED;
  }

  std::queue<rex::filesystem::Entry*> queue;
  queue.push(root);

  while (!queue.empty()) {
    auto* entry = queue.front();
    queue.pop();

    for (auto& child : entry->children()) {
      queue.push(child.get());
    }

    auto result = ExtractEntry(entry, install_path);
    if (result != X_ERROR_SUCCESS) {
      return result;
    }
  }

   
  uint32_t license_mask = 0;
  for (size_t i = 0; i < 0x10; i++) {
    if (device->header().header.licenses[i].license_flags) {
      license_mask |= device->header().header.licenses[i].license_bits;
    }
  }

   
  return WriteContentHeaderFile(0, content_data, license_mask);
}

}   
}   
}   
