#include "AppHostExports.h"

#include "AppHostExports.generated.h"

namespace appruntime {

const HostSymbolTable& firmwareHostSymbols() {
  static const HostSymbolTable table = {kHostExports, kHostExportCount, cp_host_abi_version};
  return table;
}

}  // namespace appruntime
