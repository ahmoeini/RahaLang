#include "diagnostic.hpp"

#include <sstream>

namespace raha {

const char* phaseName(ErrorPhase phase) {
    switch (phase) {
        case ErrorPhase::Syntax: return "syntax";
        case ErrorPhase::Analyze: return "analysis";
        case ErrorPhase::Runtime: return "runtime";
        case ErrorPhase::Guard: return "guard";
        case ErrorPhase::Recover: return "recover";
        case ErrorPhase::Strict: return "strict";
    }
    return "?";
}

std::string formatError(const RahaError& error) {
    std::ostringstream os;
    os << "[" << phaseName(error.phase()) << "] line " << error.line()
       << ", col " << error.col() << ": " << error.message();
    return os.str();
}

}
