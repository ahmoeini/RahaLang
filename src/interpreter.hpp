#pragma once

#include "ast.hpp"
#include "data_collector.hpp"
#include "environment.hpp"
#include "guard.hpp"
#include "precondition.hpp"
#include "recovery.hpp"
#include "types.hpp"

#include <cstdint>
#include <iosfwd>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace raha {

struct InterpreterOptions {
    bool guardsEnabled = true;
    bool strict = false;
    std::ostream* warnings = nullptr;
    std::string sourcePath;
    const std::vector<FunctionPreconditions>* preconditions = nullptr;
    bool gcEnabled = true;
    bool gcWarnOnly = false;
    bool sysAccess = false;
    DataCollector* dataCollector = nullptr;
    std::vector<std::string> scriptArgs;
};

class Interpreter {
public:
    explicit Interpreter(std::ostream& out, bool guardsEnabled = true);
    Interpreter(std::ostream& out, InterpreterOptions options);
    ~Interpreter();

    void run(const Program& program, const std::string& cliStart = "");

    static std::string effectiveStartName(const Program& program,
                                          const std::string& cliStart);

    const std::string& activeStartName() const { return activeStartName_; }
    int exitCode() const { return exitCode_; }

private:
    struct Cell {
        Value value;
        bool alive = false;
        bool initialized = true;
        bool fixed = false;
        DeclaredTypeKind lock = DeclaredTypeKind::Int;
        std::uint64_t generation = 1;
        std::string name;
    };

    struct LoopState {
        enum class Mode { Range, Index, Of };
        Mode mode = Mode::Range;
        bool active = false;
        long long current = 0;
        long long end = 0;
        Value collection;
        std::size_t index = 0;
    };

    struct Instruction {
        enum class Op {
            ExecStmt,
            Jump,
            JumpIfFalse,
            EnterScope,
            ExitScope,
            EnterLoopScope,
            ForCUpdate,
            ForInit,
            ForCheck,
            ForAdvance,
            Goto
        };

        Op op = Op::ExecStmt;
        Stmt* stmt = nullptr;
        Expr* expr = nullptr;
        Expr* expr2 = nullptr;
        int target = -1;
        int scopeId = -1;
        int loopId = -1;
        int pathId = -1;
        int varSlot = -1;
        int varDepth = 0;
        std::string name;
        int line = 0;
        int col = 0;
        LoopState::Mode loopMode = LoopState::Mode::Range;
        bool viaForeach = false;
    };

    struct CompiledFunction {
        std::vector<Instruction> code;
        std::vector<std::vector<int>> paths;
        int loopCount = 0;
        std::map<std::string, std::pair<int, int>> labels;
    };

    struct Compiler {
        explicit Compiler(Interpreter& interpreter);

        Interpreter& interp;
        CompiledFunction cf;
        std::vector<int> path;
        int nextScopeId = 1;

        struct PendingGoto {
            int index = -1;
            std::string label;
            int line = 0;
            int col = 0;
        };
        std::vector<PendingGoto> pendingGotos;

        int newScope();
        int currentPathId();
        int emit(Instruction instr);
        void compileBlockContents(const Block& block);
        void compileScopedBlock(const Block& block);
        void compileStmt(Stmt& stmt);
        void compileIf(IfStmt& stmt);
        void compileWhile(WhileStmt& stmt);
        void compileForC(ForCStmt& stmt);
        void compileForIn(ForInStmt& stmt);
        void compileForOf(ForOfStmt& stmt);
        void finish();
    };

    struct Flow {
        enum class Kind { Normal, Return } kind = Kind::Normal;
        bool hasValue = false;
        Value value;
    };

    struct MemoryReservation {
        std::uint64_t id = 0;
        std::uint64_t size = 0;
        int line = 0;
        int col = 0;
        int autofreeLine = 0;
        int autofreeCol = 0;
        std::string functionName;
        std::string variable;
        bool autofree = false;
        bool freed = false;
        bool released = false;
    };

    struct CallResult {
        bool hasValue = false;
        Value value;
    };

    static constexpr int kMaxCallDepth = 100;
    static constexpr std::size_t kOutputFlushThreshold = 64 * 1024;

    std::ostream& out_;
    mutable std::string outBuffer_;
    bool guardsEnabled_ = true;
    GuardChecker guardChecker_;
    RecoveryPolicy recovery_;
    const std::vector<FunctionPreconditions>* cachedPreconditions_ = nullptr;
    bool gcEnabled_ = true;
    bool gcWarnOnly_ = false;
    std::ostream* warnings_ = nullptr;
    DataCollector* dataCollector_ = nullptr;
    bool sysAccessCli_ = false;
    bool sysAccessEnabled_ = false;
    std::vector<std::string> scriptArgs_;
    bool inTrustedStdlib_ = false;
    int exitCode_ = 0;
    int callDepth_ = 0;
    std::map<long long, std::string> fileHandles_;
    std::set<long long> processHandles_;
    std::set<long long> windowHandles_;
    std::set<long long> socketHandles_;
    std::set<long long> databaseHandles_;
    std::vector<Cell> cells_;
    std::vector<std::size_t> freeCells_;
    std::map<std::uint64_t, MemoryReservation> reservations_;
    std::uint64_t nextHandleId_ = 1;
    std::map<const Block*, std::shared_ptr<CompiledFunction>> compiled_;
    std::map<std::string, FunctionPreconditions> preconditions_;
    std::vector<std::string> functionStack_;
    std::string activeStartName_;

    template <typename Fn>
    auto withDataPoint(RiskPointKind kind, int line, int col, Fn&& fn) -> decltype(fn());

    [[noreturn]] void fail(int line, int col, const std::string& message) const;
    void flushOutput() const;
    void appendOutput(std::string_view text) const;
    void appendFormattedValue(const Value& value) const;
    std::string currentFunctionName() const;
    PointerStatus pointerStatus(const Value& value) const;
    MemoryReservation* findReservation(const Value& handle);
    void bindAllocation(const Value& value, const std::string& variable, bool autofree,
                        int line = 0, int col = 0);
    Value allocateHandle(const Value& sizeValue, int line, int col);
    void freeHandle(const Value& handleValue, int line, int col);
    void cleanupLeaks();
    void closeOpenFileHandles();
    void closeOpenWindows();
    void closeOpenSockets();
    void closeOpenDatabases();
    void restoreTerminal();
    [[noreturn]] void sysGuardFail(const std::string& operation, const std::string& reason,
                                   int line, int col) const;
    void noteEffect(const std::string& effect);
    CallResult invokeSysBuiltin(CallExpr& expr,
                                const std::shared_ptr<Environment>& env);
    RiskPointKind callRiskKind(const CallExpr& expr,
                               const std::shared_ptr<Environment>& env) const;
    Value addValues(const Value& a, const Value& b, int line, int col) const;

    std::uint64_t createCell(const std::string& name, const Value& value, bool fixed,
                             DeclaredTypeKind lock, bool initialized = true);
    Cell& cellForSymbol(const Symbol& sym, int line, int col);
    Cell* cellForSlot(Environment* env, int depth, int slot,
                      std::uint64_t* cellIdOut = nullptr);
    void storeSlot(Environment& env, int slot, std::uint64_t cellId);
    Value readCellValue(Cell& cell, int line, int col);
    void declareVariable(const std::shared_ptr<Environment>& env, const std::string& name,
                         const Value& value, bool fixed = false,
                         DeclaredTypeKind lock = DeclaredTypeKind::Int, int slot = -1);
    void releaseEnvironmentCells(Environment& env);
    void assignCell(Cell& cell, const Value& value, int line, int col);
    Cell& derefCell(const Value& pointerValue, int line, int col);

    Flow executeStmt(Stmt& stmt, const std::shared_ptr<Environment>& env);
    Flow executeBlock(const Block& block, const std::shared_ptr<Environment>& parent);
    void runTopLevel(const Program& program);
    void runWithEntryPoint(const Program& program, const std::string& startName);
    void registerFunction(FuncDeclStmt& stmt, const std::shared_ptr<Environment>& env);

    std::shared_ptr<CompiledFunction> compileFunction(const Block& body);
    std::shared_ptr<CompiledFunction> getCompiledFunction(const FunctionDef& def);
    CallResult executeCompiledFunction(const FunctionDef& def,
                                       const std::shared_ptr<Environment>& callEnv);
    CallResult callUserFunction(const FunctionDef& def, const std::vector<Value>& args,
                                int line, int col);

    Value eval(Expr& expr, const std::shared_ptr<Environment>& env);
    Value evalBinary(BinaryExpr& expr, const std::shared_ptr<Environment>& env);
    Value evalUnary(UnaryExpr& expr, const std::shared_ptr<Environment>& env);
    Value evalIndex(IndexExpr& expr, const std::shared_ptr<Environment>& env);
    Value evalAddressOf(AddressOfExpr& expr, const std::shared_ptr<Environment>& env);
    Value evalDeref(DerefExpr& expr, const std::shared_ptr<Environment>& env);
    CallResult invokeCall(CallExpr& expr, const std::shared_ptr<Environment>& env);

    bool truthy(const Value& value, int line, int col) const;
    unsigned long long arrayIndex(const Value& value, size_t length, int line, int col) const;
    long long rangeBound(const Value& value, int line, int col, const char* which) const;

    Value convertToDeclared(DeclaredTypeKind type, const Value& value,
                            const std::string& name, int line, int col,
                            const char* entity = "variable");
    void assignPlain(const std::shared_ptr<Environment>& env, const std::string& name,
                     const Value& value, int line, int col, int slot = -1, int depth = 0);
    bool validateArrayOperand(const Value& value, int line, int col, const std::string& op) const;
};

}
