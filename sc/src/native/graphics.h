#pragma once
#include <memory>
namespace rex::system { class IGraphicsSystem; }
namespace nfsps::native {
std::unique_ptr<rex::system::IGraphicsSystem> CreateGraphics();
}
