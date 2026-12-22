#pragma once

#include <stdexcept>
#include <string>

namespace raha {

enum class ErrorPhase { Syntax, Analyze, Runtime, Guard, Recover, Strict };

const char* phaseName(ErrorPhase phase);

class RahaError : public std::runtime_error {
public:
    RahaError(ErrorPhase phase, int line, int col, const std::string& message)
        : std::runtime_error(message), phase_(phase), line_(line), col_(col) {}

    ErrorPhase phase() const noexcept { return phase_; }
    int line() const noexcept { return line_; }
    int col() const noexcept { return col_; }
    const std::string& message() const noexcept { return msg_; }

private:
    ErrorPhase phase_;
    int line_;
    int col_;
    std::string msg_ = std::runtime_error::what();
};

std::string formatError(const RahaError& error);

}
