#!/usr/bin/env python3

# Copyright 2026 The Helium Authors
# You can use, redistribute, and/or modify this source code under
# the terms of the GPL-3.0 license that can be found in the LICENSE file.
"""Script to build LLVM libraries using CMake and Ninja."""

import os
import platform
import re
import sys

GN_LLVM_LIBS_LIST_RE = re.compile(r"llvm_libs = \[(.*?)\]", re.DOTALL)
GN_LLVM_LIBS_RE = re.compile(r"\"(.*?)\"")


def extract_llvm_targets(src_root):
    """Extracts the LLVM targets specified in //third_party/llvm-libs/BUILD.gn."""
    gn_file = os.path.join(src_root, 'third_party', 'llvm-lib', 'BUILD.gn')
    with open(gn_file, 'r', encoding='utf-8') as file:
        content = file.read()

    llvm_libs_list = GN_LLVM_LIBS_LIST_RE.search(content)
    if not llvm_libs_list:
        raise ValueError('Could not find `llvm_libs = []` in `//third_party/llvm-libs/BUILD.gn`.')

    libs = GN_LLVM_LIBS_RE.findall(llvm_libs_list.group(1))
    return [f'LLVM{lib}' for lib in libs]


def get_clang_bins():
    """Returns the full paths to the prebuilt LLVM binaries from Chromium."""
    from build import LLVM_BUILD_DIR, THIRD_PARTY_DIR #pylint: disable=import-error, import-outside-toplevel

    if sys.platform == 'win32':
        clang = os.path.join(LLVM_BUILD_DIR, 'bin', 'clang-cl.exe')
        cxx = os.path.join(LLVM_BUILD_DIR, 'bin', 'clang-cl.exe')
        lld = os.path.join(LLVM_BUILD_DIR, 'bin', 'lld-link.exe')
        ninja = os.path.join(THIRD_PARTY_DIR, 'ninja', 'ninja.exe')
        # CMake has a hard time with backslashes in compiler paths:
        # https://stackoverflow.com/questions/13050827
        clang = clang.replace('\\', '/')
        cxx = cxx.replace('\\', '/')
        lld = lld.replace('\\', '/')
        ninja = ninja.replace('\\', '/')
    else:
        clang = os.path.join(LLVM_BUILD_DIR, 'bin', 'clang')
        cxx = os.path.join(LLVM_BUILD_DIR, 'bin', 'clang++')
        lld = os.path.join(LLVM_BUILD_DIR, 'bin', 'ld.lld')
        ninja = os.path.join(THIRD_PARTY_DIR, 'ninja', 'ninja')

        if sys.platform == 'darwin':
            lld = os.path.join(LLVM_BUILD_DIR, 'bin', 'ld64.lld')

    return (clang, cxx, lld, ninja)


def get_sysroot(src_dir):
    """Returns the path to the sysroot to use, if any."""
    if sys.platform.startswith('linux'):
        arch = platform.machine()
        if arch == 'x86_64':
            arch = 'amd64'

        if arch not in ('amd64', 'arm64'):
            raise NotImplementedError(f'No sysroot for linux {arch}')

        return os.path.join(src_dir, 'build', 'linux', f'debian_bullseye_{arch}-sysroot')

    return None


def prepare_build(src_root, build_dir):
    """Runs CMake to prepare the LLVM build files."""
    from build import ( #pylint: disable=import-error, import-outside-toplevel
        LLVM_DIR, AddCMakeToPath, RmTree, RunCommand,
    )

    llvm_lib_dir = LLVM_DIR + '-lib'

    clang, cxx, lld, ninja = get_clang_bins()
    targets = ';'.join(['llvm-headers'] + extract_llvm_targets(src_root))

    cmake_args = [
        '-GNinja',
        '-DCMAKE_BUILD_TYPE=Release',
        # Contrary to what the "Release+Asserts" would indicate,
        # Chromium's prebuilt LLVM has assertions disabled.
        # Matching this is important as it has ABI implications.
        '-DLLVM_ENABLE_ASSERTIONS=OFF',
        '-DLLVM_ENABLE_IO_SANDBOX=OFF',
        '-DLLVM_ENABLE_PROJECTS=',
        '-DLLVM_ENABLE_RUNTIMES=',
        '-DLLVM_TARGETS_TO_BUILD=X86;AArch64',
        '-DLLVM_ENABLE_PIC=ON',
        '-DLLVM_ENABLE_Z3_SOLVER=OFF',
        '-DBUG_REPORT_URL=https://github.com/imputnet/helium/issues/new?template=misc.md&title=[LLVM%20Plugin]:%20', #pylint: disable=line-too-long
        '-DLLVM_ENABLE_DIA_SDK=OFF',
        '-DLLVM_ENABLE_LLD=ON',
        '-DLLVM_ENABLE_PER_TARGET_RUNTIME_DIR=OFF',
        '-DLLVM_ENABLE_CURL=OFF',
        '-DLLVM_ENABLE_UNWIND_TABLES=OFF',
        # ---
        '-DLLVM_ENABLE_ZLIB=OFF',
        '-DLLVM_ENABLE_ZSTD=OFF',
        '-DLLVM_ENABLE_LZMA=OFF',
        '-DLLVM_ENABLE_LIBXML2=OFF',
        '-DLLVM_ENABLE_LIBEDIT=OFF',
        '-DLLVM_ENABLE_LIBPFM=OFF',
        '-DLLVM_ENABLE_THREADS=OFF',
        '-DLLVM_INCLUDE_UTILS=OFF',
        '-DLLVM_INCLUDE_EXAMPLES=OFF',
        '-DLLVM_INCLUDE_TESTS=OFF',
        '-DLLVM_INCLUDE_BENCHMARKS=OFF',
        '-DLLVM_INCLUDE_DOCS=OFF',
        f'-DLLVM_DISTRIBUTION_COMPONENTS={targets}',
        #---
        f'-DCMAKE_MAKE_PROGRAM={ninja}',
        f'-DCMAKE_C_COMPILER={clang}',
        f'-DCMAKE_CXX_COMPILER={cxx}',
        f'-DCMAKE_LINKER={lld}',
        f'-DCMAKE_EXE_LINKER_FLAGS=--ld-path={lld}',
        f'-DCMAKE_INSTALL_PREFIX={llvm_lib_dir}',
    ]

    sysroot = get_sysroot(src_root)
    if sysroot:
        cmake_args += [f'-DCMAKE_SYSROOT={sysroot}']

    AddCMakeToPath()
    if os.path.exists(build_dir):
        RmTree(build_dir)

    RunCommand(['cmake', os.path.join(LLVM_DIR, 'llvm'), f'-B{build_dir}'] + cmake_args)


def build_llvm(build_dir):
    """Compiles the LLVM libraries with Ninja."""
    from build import RunCommand #pylint: disable=import-error, import-outside-toplevel
    _, _, _, ninja = get_clang_bins()

    RunCommand([ninja, '-C', build_dir, 'install-distribution'])


def main():
    """CLI Entrypoint"""
    src_root = os.path.abspath(sys.argv[1])
    build_dir = os.path.abspath(sys.argv[2])

    sys.path.insert(0, os.path.join(src_root, 'tools', 'clang', 'scripts'))
    prepare_build(src_root, build_dir)
    build_llvm(build_dir)


if __name__ == '__main__':
    main()
