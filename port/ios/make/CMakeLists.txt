# built as a part of LLVM (LLVM_EXTERNAL_PROJECTS=maker, ../build.sh tools): only what tools.cpp needs of it
include_directories(${LLVM_MAIN_SRC_DIR}/../clang/include ${LLVM_BINARY_DIR}/tools/clang/include ${LLVM_MAIN_SRC_DIR}/../lld/include)
add_llvm_library(maker SHARED tools.cpp LINK_COMPONENTS AArch64CodeGen AArch64AsmParser AArch64Desc AArch64Info Support LINK_LIBS clangBasic clangCodeGen clangDriver clangFrontend lldCommon lldMachO)
