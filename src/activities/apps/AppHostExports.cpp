#include "AppHostExports.h"

#include "AppHostExports.generated.h"

namespace appruntime {

const HostSymbolTable& firmwareHostSymbols() {
  static const HostSymbolTable table = {kHostExports, kHostExportCount, kHostExportAbiVersion};
  return table;
}

}  // namespace appruntime
