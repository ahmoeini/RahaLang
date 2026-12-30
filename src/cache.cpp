#include "cache.hpp"

#include "stdlib.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

namespace raha {

namespace {

const int kMaxStringLength = 16 * 1024 * 1024;
const int kMaxCount = 1000000;
const std::size_t kMaxPayloadSize = 64 * 1024 * 1024;
const std::uint8_t kMagic[8] = {0x52, 0x41, 0x48, 0x41, 0x43, 0x41, 0x43, 0x48};

void appendU8(std::vector<std::uint8_t>& out, std::uint8_t value) {
    out.push_back(value);
}

void appendU32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFF));
    out.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    out.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFF));
    out.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFF));
}

void appendI32(std::vector<std::uint8_t>& out, int value) {
    appendU32(out, static_cast<std::uint32_t>(value));
}

void appendU64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (int i = 0; i < 8; ++i) {
        out.push_back(static_cast<std::uint8_t>((value >> (i * 8)) & 0xFF));
    }
}

void appendString(std::vector<std::uint8_t>& out, const std::string& value) {
    appendU32(out, static_cast<std::uint32_t>(value.size()));
    out.insert(out.end(), value.begin(), value.end());
}

void appendHash(std::vector<std::uint8_t>& out,
                const std::array<std::uint8_t, 32>& hash) {
    out.insert(out.end(), hash.begin(), hash.end());
}

std::uint32_t readU32At(const std::vector<std::uint8_t>& data, std::size_t offset) {
    return static_cast<std::uint32_t>(data[offset]) |
           (static_cast<std::uint32_t>(data[offset + 1]) << 8) |
           (static_cast<std::uint32_t>(data[offset + 2]) << 16) |
           (static_cast<std::uint32_t>(data[offset + 3]) << 24);
}

class BinaryReader {
public:
    explicit BinaryReader(const std::vector<std::uint8_t>& data) : data_(data) {}

    bool readU8(std::uint8_t& value) {
        if (pos_ + 1 > data_.size()) return false;
        value = data_[pos_++];
        return true;
    }

    bool readU32(std::uint32_t& value) {
        if (pos_ + 4 > data_.size()) return false;
        value = static_cast<std::uint32_t>(data_[pos_]) |
                (static_cast<std::uint32_t>(data_[pos_ + 1]) << 8) |
                (static_cast<std::uint32_t>(data_[pos_ + 2]) << 16) |
                (static_cast<std::uint32_t>(data_[pos_ + 3]) << 24);
        pos_ += 4;
        return true;
    }

    bool readI32(int& value) {
        std::uint32_t raw = 0;
        if (!readU32(raw)) return false;
        value = static_cast<int>(static_cast<std::int32_t>(raw));
        return true;
    }

    bool readU64(std::uint64_t& value) {
        if (pos_ + 8 > data_.size()) return false;
        value = 0;
        for (int i = 0; i < 8; ++i) {
            value |= static_cast<std::uint64_t>(data_[pos_ + static_cast<std::size_t>(i)])
                     << (i * 8);
        }
        pos_ += 8;
        return true;
    }

    bool readString(std::string& value) {
        std::uint32_t length = 0;
        if (!readU32(length)) return false;
        if (length > static_cast<std::uint32_t>(kMaxStringLength)) return false;
        if (pos_ + length > data_.size()) return false;
        value.assign(reinterpret_cast<const char*>(data_.data() + pos_), length);
        pos_ += length;
        return true;
    }

    bool atEnd() const { return pos_ == data_.size(); }

private:
    const std::vector<std::uint8_t>& data_;
    std::size_t pos_ = 0;
};

std::uint32_t rotateRight(std::uint32_t value, std::uint32_t count) {
    return (value >> count) | (value << (32 - count));
}

std::array<std::uint8_t, 32> sha256Bytes(const std::uint8_t* data, std::size_t length) {
    static const std::uint32_t k[64] = {
        0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
        0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
        0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
        0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
        0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
        0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
        0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
        0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
        0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
        0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
        0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
        0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
        0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
        0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
        0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
        0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u};

    std::uint32_t h[8] = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};

    std::vector<std::uint8_t> message;
    message.reserve(length + 72);
    if (data != nullptr && length > 0) message.insert(message.end(), data, data + length);
    const std::uint64_t bitLength = static_cast<std::uint64_t>(length) * 8ULL;
    message.push_back(0x80);
    while (message.size() % 64 != 56) message.push_back(0);
    for (int i = 7; i >= 0; --i) {
        message.push_back(static_cast<std::uint8_t>((bitLength >> (i * 8)) & 0xFF));
    }

    for (std::size_t offset = 0; offset < message.size(); offset += 64) {
        std::uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            const std::size_t base = offset + static_cast<std::size_t>(i) * 4;
            w[i] = (static_cast<std::uint32_t>(message[base]) << 24) |
                   (static_cast<std::uint32_t>(message[base + 1]) << 16) |
                   (static_cast<std::uint32_t>(message[base + 2]) << 8) |
                   static_cast<std::uint32_t>(message[base + 3]);
        }
        for (int i = 16; i < 64; ++i) {
            const std::uint32_t s0 = rotateRight(w[i - 15], 7) ^
                                     rotateRight(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const std::uint32_t s1 = rotateRight(w[i - 2], 17) ^
                                     rotateRight(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        std::uint32_t a = h[0];
        std::uint32_t b = h[1];
        std::uint32_t c = h[2];
        std::uint32_t d = h[3];
        std::uint32_t e = h[4];
        std::uint32_t f = h[5];
        std::uint32_t g = h[6];
        std::uint32_t hh = h[7];
        for (int i = 0; i < 64; ++i) {
            const std::uint32_t s1 = rotateRight(e, 6) ^ rotateRight(e, 11) ^
                                     rotateRight(e, 25);
            const std::uint32_t ch = (e & f) ^ ((~e) & g);
            const std::uint32_t temp1 = hh + s1 + ch + k[i] + w[i];
            const std::uint32_t s0 = rotateRight(a, 2) ^ rotateRight(a, 13) ^
                                     rotateRight(a, 22);
            const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const std::uint32_t temp2 = s0 + maj;
            hh = g;
            g = f;
            f = e;
            e = d + temp1;
            d = c;
            c = b;
            b = a;
            a = temp1 + temp2;
        }
        h[0] += a;
        h[1] += b;
        h[2] += c;
        h[3] += d;
        h[4] += e;
        h[5] += f;
        h[6] += g;
        h[7] += hh;
    }

    std::array<std::uint8_t, 32> digest{};
    for (int i = 0; i < 8; ++i) {
        digest[static_cast<std::size_t>(i) * 4] =
            static_cast<std::uint8_t>((h[i] >> 24) & 0xFF);
        digest[static_cast<std::size_t>(i) * 4 + 1] =
            static_cast<std::uint8_t>((h[i] >> 16) & 0xFF);
        digest[static_cast<std::size_t>(i) * 4 + 2] =
            static_cast<std::uint8_t>((h[i] >> 8) & 0xFF);
        digest[static_cast<std::size_t>(i) * 4 + 3] =
            static_cast<std::uint8_t>(h[i] & 0xFF);
    }
    return digest;
}

std::array<std::uint8_t, 32> sha256Bytes(const std::vector<std::uint8_t>& data) {
    return sha256Bytes(data.data(), data.size());
}

std::string bytesToHex(const std::uint8_t* data, std::size_t length) {
    static const char kHex[] = "0123456789abcdef";
    std::string out;
    out.resize(length * 2);
    for (std::size_t i = 0; i < length; ++i) {
        out[i * 2] = kHex[(data[i] >> 4) & 0x0F];
        out[i * 2 + 1] = kHex[data[i] & 0x0F];
    }
    return out;
}

std::string bytesToHex(const std::array<std::uint8_t, 32>& bytes) {
    return bytesToHex(bytes.data(), bytes.size());
}

int exprPrecedence(const Expr& expr) {
    if (auto* binary = dynamic_cast<const BinaryExpr*>(&expr)) {
        switch (binary->op) {
            case BinaryOp::Or: return 1;
            case BinaryOp::And: return 2;
            case BinaryOp::Eq:
            case BinaryOp::Ne:
            case BinaryOp::Lt:
            case BinaryOp::Gt:
            case BinaryOp::Le:
            case BinaryOp::Ge: return 4;
            case BinaryOp::Add:
            case BinaryOp::Sub: return 5;
            case BinaryOp::Mul:
            case BinaryOp::Div:
            case BinaryOp::Mod: return 6;
        }
    }
    if (auto* unary = dynamic_cast<const UnaryExpr*>(&expr)) {
        return unary->op == UnaryOp::Not ? 3 : 7;
    }
    if (dynamic_cast<const AddressOfExpr*>(&expr) != nullptr) return 7;
    if (dynamic_cast<const DerefExpr*>(&expr) != nullptr) return 7;
    if (dynamic_cast<const IndexExpr*>(&expr) != nullptr) return 8;
    return 9;
}

std::string exprText(const Expr& expr) {
    if (auto* e = dynamic_cast<const IntLitExpr*>(&expr)) {
        return std::to_string(e->value);
    }
    if (auto* e = dynamic_cast<const FloatLitExpr*>(&expr)) {
        std::ostringstream os;
        os << std::setprecision(17) << e->value;
        return os.str();
    }
    if (auto* e = dynamic_cast<const BoolLitExpr*>(&expr)) {
        return e->value ? "true" : "false";
    }
    if (auto* e = dynamic_cast<const StringLitExpr*>(&expr)) {
        std::string s = "\"";
        for (unsigned char c : e->value) {
            switch (c) {
                case '\\': s += "\\\\"; break;
                case '"': s += "\\\""; break;
                case '\n': s += "\\n"; break;
                case '\r': s += "\\r"; break;
                case '\t': s += "\\t"; break;
                case '\0': s += "\\0"; break;
                default: s.push_back(static_cast<char>(c)); break;
            }
        }
        s += "\"";
        return s;
    }
    if (auto* e = dynamic_cast<const VarExpr*>(&expr)) {
        return e->name;
    }
    if (auto* e = dynamic_cast<const ArrayLitExpr*>(&expr)) {
        std::string s = "[";
        for (std::size_t i = 0; i < e->elements.size(); ++i) {
            if (i) s += ", ";
            s += exprText(*e->elements[i]);
        }
        s += "]";
        return s;
    }
    if (auto* e = dynamic_cast<const UnaryExpr*>(&expr)) {
        if (e->op == UnaryOp::Not) {
            std::string inner = exprText(*e->operand);
            if (exprPrecedence(*e->operand) < 3) inner = "(" + inner + ")";
            return "not " + inner;
        }
        std::string inner = exprText(*e->operand);
        if (exprPrecedence(*e->operand) < 7) inner = "(" + inner + ")";
        return "-" + inner;
    }
    if (auto* e = dynamic_cast<const AddressOfExpr*>(&expr)) {
        std::string inner = exprText(*e->operand);
        if (exprPrecedence(*e->operand) < 7) inner = "(" + inner + ")";
        return "&" + inner;
    }
    if (auto* e = dynamic_cast<const DerefExpr*>(&expr)) {
        std::string inner = exprText(*e->operand);
        if (exprPrecedence(*e->operand) < 7) inner = "(" + inner + ")";
        return "*" + inner;
    }
    if (auto* e = dynamic_cast<const BinaryExpr*>(&expr)) {
        const int prec = exprPrecedence(expr);
        std::string left = exprText(*e->left);
        std::string right = exprText(*e->right);
        if (exprPrecedence(*e->left) < prec) left = "(" + left + ")";
        if (exprPrecedence(*e->right) <= prec) right = "(" + right + ")";
        return left + " " + binaryOpName(e->op) + " " + right;
    }
    if (auto* e = dynamic_cast<const IndexExpr*>(&expr)) {
        std::string target = exprText(*e->target);
        if (exprPrecedence(*e->target) < 8) target = "(" + target + ")";
        return target + "[" + exprText(*e->index) + "]";
    }
    if (auto* e = dynamic_cast<const MemberExpr*>(&expr)) {
        return exprText(*e->object) + "." + e->name;
    }
    if (auto* e = dynamic_cast<const CallExpr*>(&expr)) {
        std::string s = e->calleeExpr ? exprText(*e->calleeExpr) : e->callee;
        s += "(";
        for (std::size_t i = 0; i < e->args.size(); ++i) {
            if (i) s += ", ";
            s += exprText(*e->args[i]);
        }
        s += ")";
        return s;
    }
    return "?";
}

std::string expressionKey(int line, int col, const std::string& text) {
    return std::to_string(line) + ":" + std::to_string(col) + ":" + text;
}

void collectExpr(const Expr* expr, std::vector<const Expr*>& out) {
    if (expr == nullptr) return;
    out.push_back(expr);
    if (auto* e = dynamic_cast<const ArrayLitExpr*>(expr)) {
        for (const auto& element : e->elements) collectExpr(element.get(), out);
    } else if (auto* e = dynamic_cast<const UnaryExpr*>(expr)) {
        collectExpr(e->operand.get(), out);
    } else if (auto* e = dynamic_cast<const AddressOfExpr*>(expr)) {
        collectExpr(e->operand.get(), out);
    } else if (auto* e = dynamic_cast<const DerefExpr*>(expr)) {
        collectExpr(e->operand.get(), out);
    } else if (auto* e = dynamic_cast<const BinaryExpr*>(expr)) {
        collectExpr(e->left.get(), out);
        collectExpr(e->right.get(), out);
    } else if (auto* e = dynamic_cast<const IndexExpr*>(expr)) {
        collectExpr(e->target.get(), out);
        collectExpr(e->index.get(), out);
    } else if (auto* e = dynamic_cast<const MemberExpr*>(expr)) {
        collectExpr(e->object.get(), out);
    } else if (auto* e = dynamic_cast<const CallExpr*>(expr)) {
        collectExpr(e->calleeExpr.get(), out);
        for (const auto& arg : e->args) collectExpr(arg.get(), out);
    }
}

void collectStmtExprs(const Stmt& stmt, std::vector<const Expr*>& out) {
    if (auto* block = dynamic_cast<const Block*>(&stmt)) {
        for (const auto& child : block->statements) collectStmtExprs(*child, out);
    } else if (auto* s = dynamic_cast<const AssignStmt*>(&stmt)) {
        collectExpr(s->target.get(), out);
        collectExpr(s->value.get(), out);
    } else if (auto* s = dynamic_cast<const TypedDeclStmt*>(&stmt)) {
        collectExpr(s->init.get(), out);
    } else if (auto* s = dynamic_cast<const AutofreeDeclStmt*>(&stmt)) {
        collectExpr(s->init.get(), out);
    } else if (auto* s = dynamic_cast<const IfStmt*>(&stmt)) {
        collectExpr(s->cond.get(), out);
        collectStmtExprs(*s->thenBlock, out);
        if (s->elseBranch) collectStmtExprs(*s->elseBranch, out);
    } else if (auto* s = dynamic_cast<const WhileStmt*>(&stmt)) {
        collectExpr(s->cond.get(), out);
        collectStmtExprs(*s->body, out);
    } else if (auto* s = dynamic_cast<const ForCStmt*>(&stmt)) {
        collectExpr(s->init.get(), out);
        collectExpr(s->cond.get(), out);
        collectExpr(s->update.get(), out);
        collectStmtExprs(*s->body, out);
    } else if (auto* s = dynamic_cast<const ForInStmt*>(&stmt)) {
        collectExpr(s->collection.get(), out);
        collectExpr(s->rangeEnd.get(), out);
        collectStmtExprs(*s->body, out);
    } else if (auto* s = dynamic_cast<const ForOfStmt*>(&stmt)) {
        collectExpr(s->collection.get(), out);
        collectStmtExprs(*s->body, out);
    } else if (auto* s = dynamic_cast<const ReturnStmt*>(&stmt)) {
        collectExpr(s->value.get(), out);
    } else if (auto* s = dynamic_cast<const ExprStmt*>(&stmt)) {
        collectExpr(s->expr.get(), out);
    } else if (auto* s = dynamic_cast<const FuncDeclStmt*>(&stmt)) {
        collectStmtExprs(*s->body, out);
    }
}

struct FunctionAstInfo {
    const FuncDeclStmt* decl = nullptr;
    std::map<std::string, std::vector<const Expr*>> expressions;
};

std::vector<FunctionAstInfo> collectFunctionAstInfo(const Program& program) {
    std::vector<FunctionAstInfo> infos;
    for (const auto& stmt : program.statements) {
        auto* fn = dynamic_cast<const FuncDeclStmt*>(stmt.get());
        if (fn == nullptr) continue;
        FunctionAstInfo info;
        info.decl = fn;
        std::vector<const Expr*> expressions;
        collectStmtExprs(*fn->body, expressions);
        for (const Expr* expr : expressions) {
            info.expressions[expressionKey(expr->line, expr->col, exprText(*expr))]
                .push_back(expr);
        }
        infos.push_back(std::move(info));
    }
    return infos;
}

class GuardPlanCollector {
public:
    explicit GuardPlanCollector(std::vector<GuardDecision>& out) : out_(out) {}

    void scanProgram(const Program& program) {
        for (const auto& stmt : program.statements) {
            if (dynamic_cast<const FuncDeclStmt*>(stmt.get()) != nullptr) continue;
            scanStmt(*stmt, "");
        }
        for (const auto& stmt : program.statements) {
            auto* fn = dynamic_cast<const FuncDeclStmt*>(stmt.get());
            if (fn == nullptr) continue;
            if (fn->trustedStdlib) continue;
            scanStmt(*fn->body, fn->name);
        }
    }

private:
    std::vector<GuardDecision>& out_;

    void add(GuardDecisionKind kind, const std::string& functionName, int line,
             int col, const std::string& detail) {
        GuardDecision decision;
        decision.kind = kind;
        decision.functionName = functionName;
        decision.line = line;
        decision.col = col;
        decision.detail = detail;
        out_.push_back(std::move(decision));
    }

    void scanStmt(const Stmt& stmt, const std::string& functionName) {
        if (auto* block = dynamic_cast<const Block*>(&stmt)) {
            for (const auto& child : block->statements) scanStmt(*child, functionName);
        } else if (auto* s = dynamic_cast<const AssignStmt*>(&stmt)) {
            scanExpr(s->target.get(), functionName);
            scanExpr(s->value.get(), functionName);
        } else if (auto* s = dynamic_cast<const TypedDeclStmt*>(&stmt)) {
            scanExpr(s->init.get(), functionName);
        } else if (auto* s = dynamic_cast<const AutofreeDeclStmt*>(&stmt)) {
            scanExpr(s->init.get(), functionName);
        } else if (auto* s = dynamic_cast<const IfStmt*>(&stmt)) {
            scanExpr(s->cond.get(), functionName);
            scanStmt(*s->thenBlock, functionName);
            if (s->elseBranch) scanStmt(*s->elseBranch, functionName);
        } else if (auto* s = dynamic_cast<const WhileStmt*>(&stmt)) {
            scanExpr(s->cond.get(), functionName);
            scanStmt(*s->body, functionName);
        } else if (auto* s = dynamic_cast<const ForCStmt*>(&stmt)) {
            scanExpr(s->init.get(), functionName);
            scanExpr(s->cond.get(), functionName);
            scanExpr(s->update.get(), functionName);
            scanStmt(*s->body, functionName);
        } else if (auto* s = dynamic_cast<const ForInStmt*>(&stmt)) {
            scanExpr(s->collection.get(), functionName);
            scanExpr(s->rangeEnd.get(), functionName);
            scanStmt(*s->body, functionName);
        } else if (auto* s = dynamic_cast<const ForOfStmt*>(&stmt)) {
            scanExpr(s->collection.get(), functionName);
            scanStmt(*s->body, functionName);
        } else if (auto* s = dynamic_cast<const ReturnStmt*>(&stmt)) {
            scanExpr(s->value.get(), functionName);
        } else if (auto* s = dynamic_cast<const ExprStmt*>(&stmt)) {
            scanExpr(s->expr.get(), functionName);
        }
    }

    void scanExpr(const Expr* expr, const std::string& functionName) {
        if (expr == nullptr) return;
        if (auto* e = dynamic_cast<const IndexExpr*>(expr)) {
            add(GuardDecisionKind::ArrayIndex, functionName, expr->line, expr->col,
                "array index");
            scanExpr(e->target.get(), functionName);
            scanExpr(e->index.get(), functionName);
        } else if (auto* e = dynamic_cast<const BinaryExpr*>(expr)) {
            if (e->op == BinaryOp::Div) {
                add(GuardDecisionKind::Division, functionName, expr->line, expr->col,
                    "division");
            } else if (e->op == BinaryOp::Mod) {
                add(GuardDecisionKind::Modulo, functionName, expr->line, expr->col,
                    "modulo");
            }
            scanExpr(e->left.get(), functionName);
            scanExpr(e->right.get(), functionName);
        } else if (auto* e = dynamic_cast<const DerefExpr*>(expr)) {
            add(GuardDecisionKind::Dereference, functionName, expr->line, expr->col,
                "dereference");
            scanExpr(e->operand.get(), functionName);
        } else if (auto* e = dynamic_cast<const ArrayLitExpr*>(expr)) {
            for (const auto& element : e->elements) scanExpr(element.get(), functionName);
        } else if (auto* e = dynamic_cast<const UnaryExpr*>(expr)) {
            scanExpr(e->operand.get(), functionName);
        } else if (auto* e = dynamic_cast<const AddressOfExpr*>(expr)) {
            scanExpr(e->operand.get(), functionName);
        } else if (auto* e = dynamic_cast<const MemberExpr*>(expr)) {
            scanExpr(e->object.get(), functionName);
        } else if (auto* e = dynamic_cast<const CallExpr*>(expr)) {
            scanExpr(e->calleeExpr.get(), functionName);
            for (const auto& arg : e->args) scanExpr(arg.get(), functionName);
        }
    }
};

void appendRequirement(std::vector<std::uint8_t>& out, const PreconditionRequirement& req) {
    appendU8(out, static_cast<std::uint8_t>(req.kind));
    appendString(out, req.text);
    const bool hasExpression = req.expression != nullptr;
    appendU8(out, hasExpression ? 1 : 0);
    if (hasExpression) {
        appendI32(out, req.expressionLine);
        appendI32(out, req.expressionCol);
        appendString(out, exprText(*req.expression));
    }
    appendString(out, req.parameter);
    appendU8(out, static_cast<std::uint8_t>(req.upperKind));
    appendString(out, req.upperName);
    appendU64(out, static_cast<std::uint64_t>(req.upperLength));
    appendU8(out, req.entryCheckable ? 1 : 0);
}

void appendRiskPoint(std::vector<std::uint8_t>& out, const RiskPointRecord& point) {
    appendString(out, point.section);
    appendU8(out, static_cast<std::uint8_t>(point.kind));
    appendI32(out, point.line);
    appendI32(out, point.col);
    appendString(out, point.text);
    for (int value : point.features.values) {
        appendU8(out, static_cast<std::uint8_t>(value));
    }
    appendI32(out, point.heuristicScore);
    appendI32(out, point.nnScore);
    appendI32(out, point.finalScore);
    appendString(out, point.packageName);
    appendString(out, point.packageVersion);
    appendString(out, point.packageRoot);
    appendString(out, point.packageFunction);
    appendI32(out, point.packageScore);
    appendU8(out, point.packageTrusted ? 1 : 0);
}

std::vector<std::uint8_t> serializeAnalysis(const CachedAnalysis& analysis) {
    std::vector<std::uint8_t> out;
    appendHash(out, analysis.sourceHash);
    appendU32(out, static_cast<std::uint32_t>(analysis.preconditions.size()));
    for (const auto& function : analysis.preconditions) {
        appendString(out, function.functionName);
        appendU32(out, static_cast<std::uint32_t>(function.parameters.size()));
        for (const auto& parameter : function.parameters) appendString(out, parameter);
        appendU32(out, static_cast<std::uint32_t>(function.requirements.size()));
        for (const auto& requirement : function.requirements) {
            appendRequirement(out, requirement);
        }
    }
    appendString(out, analysis.riskReport);
    appendU32(out, static_cast<std::uint32_t>(analysis.riskPoints.size()));
    for (const auto& point : analysis.riskPoints) appendRiskPoint(out, point);
    appendU32(out, static_cast<std::uint32_t>(analysis.guardDecisions.size()));
    for (const auto& decision : analysis.guardDecisions) {
        appendU8(out, static_cast<std::uint8_t>(decision.kind));
        appendString(out, decision.functionName);
        appendI32(out, decision.line);
        appendI32(out, decision.col);
        appendString(out, decision.detail);
    }
    appendU32(out, static_cast<std::uint32_t>(analysis.memoryAnalysis.size()));
    for (const auto& record : analysis.memoryAnalysis) {
        appendU8(out, static_cast<std::uint8_t>(record.kind));
        appendString(out, record.functionName);
        appendI32(out, record.line);
        appendI32(out, record.col);
        appendString(out, record.variable);
        appendString(out, record.detail);
    }
    return out;
}

bool readRequirement(BinaryReader& reader,
                     const std::map<std::string, FunctionAstInfo>& infos,
                     const std::string& functionName, PreconditionRequirement& req) {
    std::uint8_t kindByte = 0;
    if (!reader.readU8(kindByte) || kindByte > 3) return false;
    req.kind = static_cast<PreconditionKind>(kindByte);
    if (!reader.readString(req.text) || req.text.empty()) return false;
    std::uint8_t hasExpression = 0;
    if (!reader.readU8(hasExpression) || hasExpression > 1) return false;
    const bool needsExpression =
        req.kind == PreconditionKind::IndexBounds || req.kind == PreconditionKind::NonZero;
    if (needsExpression != (hasExpression == 1)) return false;
    if (hasExpression == 1) {
        if (!reader.readI32(req.expressionLine) || !reader.readI32(req.expressionCol)) {
            return false;
        }
        std::string storedText;
        if (!reader.readString(storedText) || storedText.empty()) return false;
        if (req.expressionLine <= 0 || req.expressionCol <= 0) return false;
        auto fnIt = infos.find(functionName);
        if (fnIt == infos.end()) return false;
        auto exprIt = fnIt->second.expressions.find(
            expressionKey(req.expressionLine, req.expressionCol, storedText));
        if (exprIt == fnIt->second.expressions.end() || exprIt->second.empty()) return false;
        const Expr* candidate = exprIt->second.front();
        if (candidate == nullptr || exprText(*candidate) != storedText) return false;
        req.expression = candidate;
    }
    if (!reader.readString(req.parameter)) return false;
    std::uint8_t upperByte = 0;
    if (!reader.readU8(upperByte) || upperByte > 2) return false;
    req.upperKind = static_cast<PreconditionUpperKind>(upperByte);
    if (!reader.readString(req.upperName)) return false;
    std::uint64_t upperLength = 0;
    if (!reader.readU64(upperLength)) return false;
    if (upperLength > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
        return false;
    }
    req.upperLength = static_cast<std::size_t>(upperLength);
    std::uint8_t entryByte = 0;
    if (!reader.readU8(entryByte) || entryByte > 1) return false;
    req.entryCheckable = entryByte == 1;
    return true;
}

bool readRiskPoint(BinaryReader& reader, RiskPointRecord& point) {
    if (!reader.readString(point.section) || point.section.empty()) return false;
    std::uint8_t kindByte = 0;
    if (!reader.readU8(kindByte) || kindByte > 12) return false;
    point.kind = static_cast<RiskPointKind>(kindByte);
    if (!reader.readI32(point.line) || !reader.readI32(point.col)) return false;
    if (point.line <= 0 || point.col <= 0) return false;
    if (!reader.readString(point.text) || point.text.empty()) return false;
    for (int i = 0; i < kRiskNnInputCount; ++i) {
        std::uint8_t value = 0;
        if (!reader.readU8(value)) return false;
        point.features.values[static_cast<std::size_t>(i)] = static_cast<int>(value);
    }
    point.features.line = point.line;
    point.features.col = point.col;
    point.features.text = point.text;
    if (!reader.readI32(point.heuristicScore) || !reader.readI32(point.nnScore) ||
        !reader.readI32(point.finalScore)) {
        return false;
    }
    if (!reader.readString(point.packageName) || !reader.readString(point.packageVersion) ||
        !reader.readString(point.packageRoot) || !reader.readString(point.packageFunction) ||
        !reader.readI32(point.packageScore)) {
        return false;
    }
    std::uint8_t trustedByte = 0;
    if (!reader.readU8(trustedByte) || trustedByte > 1) return false;
    point.packageTrusted = trustedByte == 1;
    if (point.heuristicScore < 1 || point.heuristicScore > 10 ||
        point.finalScore < 1 || point.finalScore > 10) {
        return false;
    }
    if (point.packageName.empty() != point.packageRoot.empty() ||
        point.packageName.empty() != point.packageFunction.empty()) {
        return false;
    }
    if (point.packageScore < -1 || point.packageScore > 10) return false;
    if (point.packageScore == 0) return false;
    if (point.packageScore == -1 && point.packageTrusted) return false;
    if (point.packageName.empty() &&
        (point.packageScore != -1 || point.packageTrusted)) {
        return false;
    }
    if (riskPointUsesNn(point.kind)) {
        if (point.nnScore < 1 || point.nnScore > 10) return false;
        if (point.finalScore != riskPackageFinalScore(point.heuristicScore, point.nnScore,
                                                      point.packageScore,
                                                      point.packageTrusted)) {
            return false;
        }
    } else if (point.nnScore != -1 || point.finalScore != point.heuristicScore ||
               point.packageScore != -1 || point.packageTrusted) {
        return false;
    }
    return true;
}

bool deserializeAnalysis(const std::vector<std::uint8_t>& payload, const Program& program,
                         CachedAnalysis& analysis) {
    BinaryReader reader(payload);
    for (std::size_t i = 0; i < analysis.sourceHash.size(); ++i) {
        if (!reader.readU8(analysis.sourceHash[i])) return false;
    }
    std::map<std::string, FunctionAstInfo> infos;
    for (auto& info : collectFunctionAstInfo(program)) {
        infos[info.decl->name] = std::move(info);
    }
    std::uint32_t functionCount = 0;
    if (!reader.readU32(functionCount) || functionCount > kMaxCount) return false;
    std::set<std::string> seenFunctions;
    for (std::uint32_t i = 0; i < functionCount; ++i) {
        FunctionPreconditions function;
        if (!reader.readString(function.functionName) || function.functionName.empty()) {
            return false;
        }
        if (!seenFunctions.insert(function.functionName).second) return false;
        auto fnIt = infos.find(function.functionName);
        if (fnIt == infos.end()) return false;
        std::uint32_t paramCount = 0;
        if (!reader.readU32(paramCount) || paramCount > kMaxCount) return false;
        if (paramCount != fnIt->second.decl->params.size()) return false;
        for (std::uint32_t j = 0; j < paramCount; ++j) {
            std::string parameter;
            if (!reader.readString(parameter)) return false;
            if (parameter != fnIt->second.decl->params[j].name) return false;
            function.parameters.push_back(parameter);
        }
        std::uint32_t requirementCount = 0;
        if (!reader.readU32(requirementCount) || requirementCount > kMaxCount) return false;
        for (std::uint32_t j = 0; j < requirementCount; ++j) {
            PreconditionRequirement requirement;
            if (!readRequirement(reader, infos, function.functionName, requirement)) {
                return false;
            }
            function.requirements.push_back(std::move(requirement));
        }
        analysis.preconditions.push_back(std::move(function));
    }
    if (!reader.readString(analysis.riskReport) || analysis.riskReport.empty()) return false;
    if (analysis.riskReport.back() != '\n') return false;
    std::uint32_t riskPointCount = 0;
    if (!reader.readU32(riskPointCount) || riskPointCount > kMaxCount) return false;
    for (std::uint32_t i = 0; i < riskPointCount; ++i) {
        RiskPointRecord point;
        if (!readRiskPoint(reader, point)) return false;
        analysis.riskPoints.push_back(std::move(point));
    }
    std::uint32_t decisionCount = 0;
    if (!reader.readU32(decisionCount) || decisionCount > kMaxCount) return false;
    for (std::uint32_t i = 0; i < decisionCount; ++i) {
        GuardDecision decision;
        std::uint8_t kindByte = 0;
        if (!reader.readU8(kindByte) || kindByte > 4) return false;
        decision.kind = static_cast<GuardDecisionKind>(kindByte);
        if (!reader.readString(decision.functionName)) return false;
        if (!decision.functionName.empty() && infos.find(decision.functionName) == infos.end()) {
            return false;
        }
        if (!reader.readI32(decision.line) || !reader.readI32(decision.col)) return false;
        if (decision.line <= 0 || decision.col <= 0) return false;
        if (!reader.readString(decision.detail) || decision.detail.empty()) return false;
        analysis.guardDecisions.push_back(std::move(decision));
    }
    std::uint32_t memoryCount = 0;
    if (!reader.readU32(memoryCount) || memoryCount > kMaxCount) return false;
    for (std::uint32_t i = 0; i < memoryCount; ++i) {
        MemoryAnalysisRecord record;
        std::uint8_t kindByte = 0;
        if (!reader.readU8(kindByte) || kindByte > 2) return false;
        record.kind = static_cast<MemoryAnalysisKind>(kindByte);
        if (!reader.readString(record.functionName)) return false;
        if (!record.functionName.empty() &&
            infos.find(record.functionName) == infos.end()) {
            return false;
        }
        if (!reader.readI32(record.line) || !reader.readI32(record.col)) return false;
        if (record.line <= 0 || record.col <= 0) return false;
        if (!reader.readString(record.variable)) return false;
        if (!reader.readString(record.detail) || record.detail.empty()) return false;
        if (record.kind == MemoryAnalysisKind::Autofree) {
            if (record.variable.empty() || record.detail != "autofree") return false;
        } else {
            if (!record.variable.empty()) return false;
            if (record.kind == MemoryAnalysisKind::Alloc && record.detail != "alloc") {
                return false;
            }
            if (record.kind == MemoryAnalysisKind::Free && record.detail != "free") {
                return false;
            }
        }
        analysis.memoryAnalysis.push_back(std::move(record));
    }
    return reader.atEnd();
}

std::uint64_t readU64At(const std::vector<std::uint8_t>& data, std::size_t offset) {
    std::uint64_t value = 0;
    for (int i = 0; i < 8; ++i) {
        value |= static_cast<std::uint64_t>(data[offset + static_cast<std::size_t>(i)])
                 << (i * 8);
    }
    return value;
}

bool hasMagic(const std::vector<std::uint8_t>& data) {
    for (std::size_t i = 0; i < 8; ++i) {
        if (data[i] != kMagic[i]) return false;
    }
    return true;
}

const std::size_t kCacheHeaderSize = 84;

}

std::string sha256Hex(const std::string& data) {
    return bytesToHex(sha256Bytes(reinterpret_cast<const std::uint8_t*>(data.data()),
                                  data.size()));
}

CacheKeyBytes computeCacheKey(const std::string& source, const CacheConfig& config,
                              const CacheKeyInputs& inputs) {
    std::vector<std::uint8_t> material;
    appendString(material, source);
    appendString(material, inputs.interpreterVersion);
    appendI32(material, inputs.heuristicVersion);
    appendI32(material, inputs.nnVersion);
    appendI32(material, inputs.boundaryThreshold);
    appendI32(material, inputs.highThreshold);
    appendI32(material, inputs.formatVersion);
    appendI32(material, inputs.packageVersion);
    appendString(material, inputs.packageFingerprint);
    appendU8(material, config.guardsEnabled ? 1 : 0);
    appendU8(material, config.strict ? 1 : 0);
    appendU8(material, config.accessibleMemory ? 1 : 0);
    appendU8(material, config.sysAccess ? 1 : 0);
    appendString(material, config.startName);
    appendString(material, embeddedStdlibHash());
    appendString(material, embeddedNetModuleHash());
    appendString(material, embeddedTermModuleHash());
    appendString(material, embeddedSqliteModuleHash());
    appendString(material, embeddedMysqlModuleHash());
    appendString(material, embeddedPostgresModuleHash());
    appendString(material, embeddedMongoModuleHash());
    return sha256Bytes(material);
}

std::string cacheKeyHex(const std::string& source, const CacheConfig& config,
                        const CacheKeyInputs& inputs) {
    return bytesToHex(computeCacheKey(source, config, inputs));
}

std::string cacheDirectoryPath(const std::string& sourcePath) {
    std::filesystem::path source(sourcePath);
    std::filesystem::path parent = source.parent_path();
    if (parent.empty()) parent = ".";
    return (parent / ".raha_cache").string();
}

std::string cacheFilePath(const std::string& sourcePath, const std::string& keyHex) {
    std::filesystem::path directory(cacheDirectoryPath(sourcePath));
    return (directory / (keyHex + ".cache")).string();
}

CachedAnalysis buildCachedAnalysis(const Program& program,
                                   const std::vector<FunctionPreconditions>& preconditions,
                                   const RiskAnalysisResult& risk, bool guardsEnabled) {
    CachedAnalysis analysis;
    analysis.preconditions = preconditions;
    analysis.riskReport = risk.report;
    analysis.riskPoints = risk.points;
    analysis.memoryAnalysis = collectMemoryAnalysis(program);
    if (guardsEnabled) {
        GuardPlanCollector collector(analysis.guardDecisions);
        collector.scanProgram(program);
        for (const auto& function : preconditions) {
            bool hasEntryCheck = false;
            for (const auto& requirement : function.requirements) {
                if (requirement.entryCheckable) {
                    hasEntryCheck = true;
                    break;
                }
            }
            if (!hasEntryCheck) continue;
            GuardDecision decision;
            decision.kind = GuardDecisionKind::Entry;
            decision.functionName = function.functionName;
            decision.line = 1;
            decision.col = 1;
            for (const auto& stmt : program.statements) {
                auto* decl = dynamic_cast<const FuncDeclStmt*>(stmt.get());
                if (decl != nullptr && decl->name == function.functionName) {
                    decision.line = decl->line;
                    decision.col = decl->col;
                    break;
                }
            }
            decision.detail = "entry preconditions";
            analysis.guardDecisions.push_back(std::move(decision));
        }
    }
    return analysis;
}

bool writeCache(const std::string& sourcePath, const std::string& source,
                const CacheConfig& config, const CachedAnalysis& analysis,
                const CacheKeyInputs& inputs) {
    try {
        CachedAnalysis stored = analysis;
        stored.sourceHash =
            sha256Bytes(reinterpret_cast<const std::uint8_t*>(source.data()), source.size());
        const std::vector<std::uint8_t> payload = serializeAnalysis(stored);
        if (payload.size() > kMaxPayloadSize) return false;
        const CacheKeyBytes key = computeCacheKey(source, config, inputs);
        const std::string keyHex = bytesToHex(key);
        std::filesystem::path directory(cacheDirectoryPath(sourcePath));
        std::error_code ec;
        std::filesystem::create_directories(directory, ec);
        if (ec) return false;
        std::filesystem::path target = cacheFilePath(sourcePath, keyHex);
        std::filesystem::path temporary = directory / (keyHex + ".tmp");
        std::vector<std::uint8_t> file;
        file.reserve(kCacheHeaderSize + payload.size());
        for (std::size_t i = 0; i < 8; ++i) file.push_back(kMagic[i]);
        appendU32(file, static_cast<std::uint32_t>(inputs.formatVersion));
        appendHash(file, key);
        appendU64(file, static_cast<std::uint64_t>(payload.size()));
        appendHash(file, sha256Bytes(payload));
        file.insert(file.end(), payload.begin(), payload.end());
        {
            std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
            if (!out) return false;
            out.write(reinterpret_cast<const char*>(file.data()),
                      static_cast<std::streamsize>(file.size()));
            out.flush();
            if (!out) return false;
        }
        ec.clear();
        std::filesystem::remove(target, ec);
        ec.clear();
        std::filesystem::rename(temporary, target, ec);
        if (ec) {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            return false;
        }
        return true;
    } catch (...) {
        return false;
    }
}

CacheLoadResult readCache(const std::string& sourcePath, const std::string& source,
                          const CacheConfig& config, const Program& program,
                          const CacheKeyInputs& inputs) {
    CacheLoadResult result;
    result.status = CacheStatus::Invalid;
    try {
        const CacheKeyBytes expectedKey = computeCacheKey(source, config, inputs);
        const std::string keyHex = bytesToHex(expectedKey);
        std::filesystem::path file(cacheFilePath(sourcePath, keyHex));
        std::error_code ec;
        const bool exists = std::filesystem::exists(file, ec);
        if (ec) return result;
        if (!exists) {
            result.status = CacheStatus::Miss;
            return result;
        }
        if (!std::filesystem::is_regular_file(file, ec) || ec) return result;
        const std::uintmax_t fileSize = std::filesystem::file_size(file, ec);
        if (ec) return result;
        if (fileSize < kCacheHeaderSize ||
            fileSize > static_cast<std::uintmax_t>(kCacheHeaderSize + kMaxPayloadSize)) {
            return result;
        }
        std::vector<std::uint8_t> data(static_cast<std::size_t>(fileSize));
        std::ifstream in(file, std::ios::binary);
        if (!in) return result;
        in.read(reinterpret_cast<char*>(data.data()),
                static_cast<std::streamsize>(data.size()));
        if (!in || static_cast<std::size_t>(in.gcount()) != data.size()) return result;
        if (!hasMagic(data)) return result;
        if (readU32At(data, 8) != static_cast<std::uint32_t>(inputs.formatVersion)) {
            return result;
        }
        for (std::size_t i = 0; i < expectedKey.size(); ++i) {
            if (data[12 + i] != expectedKey[i]) return result;
        }
        const std::uint64_t payloadSize = readU64At(data, 44);
        if (payloadSize > static_cast<std::uint64_t>(kMaxPayloadSize)) return result;
        if (payloadSize != static_cast<std::uint64_t>(data.size() - kCacheHeaderSize)) {
            return result;
        }
        const std::uint8_t* payload = data.data() + kCacheHeaderSize;
        const std::array<std::uint8_t, 32> payloadHash =
            sha256Bytes(payload, static_cast<std::size_t>(payloadSize));
        for (std::size_t i = 0; i < payloadHash.size(); ++i) {
            if (data[52 + i] != payloadHash[i]) return result;
        }
        std::vector<std::uint8_t> payloadBytes(payload, payload + payloadSize);
        CachedAnalysis analysis;
        if (!deserializeAnalysis(payloadBytes, program, analysis)) return result;
        const CacheKeyBytes expectedSourceHash =
            sha256Bytes(reinterpret_cast<const std::uint8_t*>(source.data()), source.size());
        if (analysis.sourceHash != expectedSourceHash) return result;
        RiskAnalyzer riskAnalyzer;
        const std::vector<RiskPointRecord> freshPoints =
            riskAnalyzer.collectPoints(program, analysis.preconditions);
        if (freshPoints.size() != analysis.riskPoints.size()) return result;
        for (std::size_t i = 0; i < freshPoints.size(); ++i) {
            const RiskPointRecord& cached = analysis.riskPoints[i];
            const RiskPointRecord& fresh = freshPoints[i];
            if (cached.section != fresh.section || cached.kind != fresh.kind ||
                cached.line != fresh.line || cached.col != fresh.col ||
                cached.text != fresh.text ||
                cached.features.values != fresh.features.values ||
                cached.heuristicScore != fresh.heuristicScore ||
                cached.packageName != fresh.packageName ||
                cached.packageVersion != fresh.packageVersion ||
                cached.packageRoot != fresh.packageRoot ||
                cached.packageFunction != fresh.packageFunction) {
                return result;
            }
            if (riskPointUsesNn(cached.kind)) {
                if (cached.nnScore < 1 || cached.nnScore > 10 ||
                    cached.finalScore !=
                        riskPackageFinalScore(cached.heuristicScore, cached.nnScore,
                                              cached.packageScore, cached.packageTrusted)) {
                    return result;
                }
            } else if (cached.nnScore != -1 ||
                       cached.finalScore != cached.heuristicScore ||
                       cached.packageScore != -1 || cached.packageTrusted) {
                return result;
            }
        }
        if (renderRiskReport(analysis.riskPoints, RiskDebugMode::None) !=
            analysis.riskReport) {
            return result;
        }
        const std::vector<MemoryAnalysisRecord> freshMemory =
            collectMemoryAnalysis(program);
        if (freshMemory.size() != analysis.memoryAnalysis.size()) return result;
        for (std::size_t i = 0; i < freshMemory.size(); ++i) {
            const MemoryAnalysisRecord& cached = analysis.memoryAnalysis[i];
            const MemoryAnalysisRecord& fresh = freshMemory[i];
            if (cached.kind != fresh.kind || cached.functionName != fresh.functionName ||
                cached.line != fresh.line || cached.col != fresh.col ||
                cached.variable != fresh.variable || cached.detail != fresh.detail) {
                return result;
            }
        }
        result.analysis = std::move(analysis);
        result.status = CacheStatus::Hit;
        return result;
    } catch (...) {
        result.status = CacheStatus::Invalid;
        result.analysis = CachedAnalysis();
        return result;
    }
}

bool clearCache(const std::string& sourcePath) {
    try {
        std::error_code ec;
        std::filesystem::remove_all(cacheDirectoryPath(sourcePath), ec);
        return !ec;
    } catch (...) {
        return false;
    }
}

}
