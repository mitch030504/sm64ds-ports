// port/ios/make/tools.cpp: Clang and its linker as two functions, for the app to build the game on the iPhone, where no program may start another one. LLVM's CMake builds it: CMakeLists.txt, ../build.sh tools.
// tool_clang may run on many threads at once; tool_link one at a time. What they have to say goes into `said`. 0: it worked.
#include "clang/Basic/DiagnosticIDs.h"
#include "clang/Basic/DiagnosticOptions.h"
#include "clang/CodeGen/CodeGenAction.h"
#include "clang/Driver/Compilation.h"
#include "clang/Driver/Driver.h"
#include "clang/Frontend/CompilerInstance.h"
#include "clang/Frontend/CompilerInvocation.h"
#include "clang/Frontend/TextDiagnosticPrinter.h"
#include "lld/Common/Driver.h"
#include "llvm/Support/CrashRecoveryContext.h"
#include "llvm/Support/TargetSelect.h"
#include "llvm/Support/VirtualFileSystem.h"
#include "llvm/Support/raw_ostream.h"
#include <cstdio>
#include <mutex>
LLD_HAS_DRIVER(macho)
using namespace clang;
#define OUT extern "C" __attribute__((visibility("default")))

static int tell(const std::string &s, char *said, int room) { if (room > 0) snprintf(said, room, "%s", s.c_str()); return 0; }

static bool compile(llvm::ArrayRef<const char *> args, llvm::raw_ostream &log)
{
    DiagnosticOptions how; TextDiagnosticPrinter show(log, how);
    DiagnosticsEngine told(DiagnosticIDs::create(), how, &show, false);
    driver::Driver d(args[0], "arm64-apple-ios16.0", told);
    const std::unique_ptr<driver::Compilation> c(d.BuildCompilation(args));
    if (!c || told.hasErrorOccurred()) return false;
    for (const driver::Command &job : c->getJobs()) {                    // one: only -c is asked for
        auto what = std::make_shared<CompilerInvocation>();
        if (!CompilerInvocation::CreateFromArgs(*what, job.getArguments(), told, args[0])) return false;
        what->getFrontendOpts().DisableFree = what->getCodeGenOpts().DisableFree = false;            // the process goes on: it wants the memory back
        CompilerInstance one(std::move(what));
        one.createVirtualFileSystem(llvm::vfs::getRealFileSystem(), &show); one.createDiagnostics(&show, false);
        EmitObjAction act;
        if (!one.ExecuteAction(act)) return false;
    }
    return true;
}

OUT int tool_clang(int n, const char *const *args, char *said, int room)
{
    static std::once_flag once;
    std::call_once(once, [] { LLVMInitializeAArch64TargetInfo(); LLVMInitializeAArch64Target(); LLVMInitializeAArch64TargetMC(); LLVMInitializeAArch64AsmPrinter(); LLVMInitializeAArch64AsmParser(); });
    std::string s; llvm::raw_string_ostream log(s); bool ok = false;
    llvm::CrashRecoveryContext safe;
    if (!safe.RunSafelyOnThread([&] { ok = compile(llvm::ArrayRef(args, n), log); }, 8 << 20)) log << "the compiler broke off";     // Clang wants 8 MB of stack
    tell(s, said, room); return !ok;
}

OUT int tool_link(int n, const char *const *args, char *said, int room)
{
    std::string s; llvm::raw_string_ostream log(s);
    const lld::Result r = lld::lldMain(llvm::ArrayRef(args, n), log, log, {{lld::Darwin, &lld::macho::link}});
    tell(s, said, room); return r.retCode;
}
