#!/usr/bin/env python3
# Copyright 2026 The AhoiBrowser Authors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compiles ahoi_translate_bridge.swift into libahoi_translate_bridge.dylib.

Uses the Swift compiler and the macOS SDK of the selected Xcode. The library
targets macOS 26.0, the first release whose Translation framework works
without an interface of its own; the browser loads it only there.
"""

import argparse
import subprocess
import sys

_ARCHITECTURES = {'arm64': 'arm64', 'x64': 'x86_64'}
_INSTALL_NAME = '@rpath/libahoi_translate_bridge.dylib'


def _xcrun(*arguments):
  return subprocess.check_output(['xcrun', *arguments], text=True).strip()


def main():
  parser = argparse.ArgumentParser(description=__doc__)
  parser.add_argument('--source', required=True)
  parser.add_argument('--output', required=True)
  parser.add_argument('--module-cache', required=True)
  parser.add_argument('--target-cpu', required=True, choices=_ARCHITECTURES)
  options = parser.parse_args()

  command = [
      _xcrun('--find', 'swiftc'),
      '-O',
      '-swift-version', '5',
      '-target', f'{_ARCHITECTURES[options.target_cpu]}-apple-macos26.0',
      '-sdk', _xcrun('--sdk', 'macosx', '--show-sdk-path'),
      '-module-cache-path', options.module_cache,
      '-emit-library',
      '-module-name', 'AhoiTranslateBridge',
      '-Xlinker', '-install_name', '-Xlinker', _INSTALL_NAME,
      '-o', options.output,
      options.source,
  ]
  return subprocess.run(command, check=False).returncode


if __name__ == '__main__':
  sys.exit(main())
