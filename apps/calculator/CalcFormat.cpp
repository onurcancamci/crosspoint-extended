#include "CalcFormat.h"

#include <cstdio>
#include <cstring>

#include "CalcUnit.h"

namespace calc {

int formatValue(const Value& value, const ValueWorkspace* workspace, char* out, const size_t size,
                const NumberFormatSettings& settings) {
  if (out == nullptr || size == 0) return 0;
  out[0] = '\0';
  switch (value.kind) {
    case ValueKind::Invalid:
      return std::snprintf(out, size, "?");
    case ValueKind::Real:
      return formatNumber(value.payload.real, out, size, settings);
    case ValueKind::Rational:
      return formatRational(value.payload.rational, out, size, settings);
    case ValueKind::Complex:
      return formatComplex(value.payload.complex, out, size, settings);
    case ValueKind::Bool:
      return std::snprintf(out, size, "%s", value.payload.boolean ? "true" : "false");
    case ValueKind::List: {
      if (workspace == nullptr) return 0;
      const ValueList* list = workspace->listAt(value.payload.handle);
      if (list == nullptr) return 0;
      size_t used = 0;
      if (size < 3) return 0;
      out[used++] = '{';
      out[used] = '\0';
      for (int i = 0; i < list->length; ++i) {
        char item[64];
        if (formatValue(list->values()[i], workspace, item, sizeof(item), settings) <= 0) item[0] = '?';
        const int written = std::snprintf(out + used, size - used, "%s%s", i == 0 ? "" : ", ", item);
        if (written <= 0 || used + static_cast<size_t>(written) >= size) return 0;
        used += static_cast<size_t>(written);
      }
      if (used + 2 > size) return 0;
      out[used++] = '}';
      out[used] = '\0';
      return static_cast<int>(used);
    }
    case ValueKind::Matrix: {
      if (workspace == nullptr) return 0;
      const ValueMatrix* matrix = workspace->matrixAt(value.payload.handle);
      if (matrix == nullptr) return 0;
      size_t used = 0;
      if (size < 3) return 0;
      out[used++] = '[';
      out[used] = '\0';
      for (int row = 0; row < matrix->rows; ++row) {
        for (int col = 0; col < matrix->cols; ++col) {
          char item[64];
          if (formatValue(matrix->values()[row * matrix->cols + col], workspace, item, sizeof(item), settings) <= 0) {
            item[0] = '?';
          }
          const int written = std::snprintf(out + used, size - used, "%s%s",
                                            (row == 0 && col == 0) ? "" : (col == 0 ? "; " : ", "), item);
          if (written <= 0 || used + static_cast<size_t>(written) >= size) return 0;
          used += static_cast<size_t>(written);
        }
      }
      if (used + 2 > size) return 0;
      out[used++] = ']';
      out[used] = '\0';
      return static_cast<int>(used);
    }
    case ValueKind::Unit: {
      if (workspace == nullptr) return 0;
      const UnitQuantity* unit = workspace->unitAt(value.payload.handle);
      if (unit == nullptr) return 0;
      return formatUnitValue(*unit, settings, out, size);
    }
    case ValueKind::Symbolic:
      if (workspace == nullptr) return 0;
      return formatCasValue(workspace->cas, value.payload.handle, out, size, settings);
    case ValueKind::Text: {
      if (workspace == nullptr) return 0;
      const ValueText* text = workspace->textAt(value.payload.handle);
      if (text == nullptr) return 0;
      return std::snprintf(out, size, "%s", text->text);
    }
  }
  return 0;
}

}  // namespace calc
