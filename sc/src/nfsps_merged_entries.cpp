 












#include <cstdint>

#include <rex/logging.h>
#include <rex/runtime.h>
#include <rex/system/function_dispatcher.h>

namespace {
constexpr uint32_t kMergedEntries[] = {0x824B57E8};
}   

namespace nfsps {

void RegisterMergedEntries() {
  rex::Runtime* runtime = rex::Runtime::instance();
  rex::runtime::FunctionDispatcher* dispatcher = runtime ? runtime->function_dispatcher() : nullptr;
  if (!dispatcher) {
    REXLOG_ERROR("[entries] no function dispatcher: merged guest entries not checked");
    return;
  }
  for (const uint32_t guest : kMergedEntries) {
    if (dispatcher->GetFunction(guest)) {
      REXLOG_INFO("[entries] guest entry {:08X}: host function registered", guest);
    } else {
      REXLOG_ERROR("[entries] guest entry {:08X} has NO host function: an indirect call there is fatal (regenerate "
                   "with its config/functions.toml entry)",
                   guest);
    }
  }
}

}   
