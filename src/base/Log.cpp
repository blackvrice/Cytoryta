#include <string>

#include <axiontela/diagnostics/Log.hpp>

#include <cytoryta/base/Assert.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {
namespace {

void emit(axiontela::log::Level level, std::string_view category, std::string_view message) {
    if (!axiontela::log::enabled(level)) {
        return;
    }
    std::string cat("cytoryta.");
    cat.append(category);
    axiontela::log::write(level, cat, message);
}

} // namespace

void logWarning(std::string_view category, std::string_view message) {
    emit(axiontela::log::Level::Warn, category, message);
}

void logError(std::string_view category, std::string_view message) {
    emit(axiontela::log::Level::Error, category, message);
}

void logDebug(std::string_view category, std::string_view message) {
    emit(axiontela::log::Level::Debug, category, message);
}

} // namespace cytoryta
