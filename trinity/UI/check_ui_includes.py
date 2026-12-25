#!/usr/bin/env python3
# Copyright (c) 2026 CCP ehf.
"""Checks which headers the UI tree includes, so that its layers stay apart.

    UI/Layout/           only the C++ standard library and its own headers; its tests also gtest
    UI/, Tr2Ui files     nothing from Sprite2d/ or Font/
    Sprite2d/            nothing of the UI tree but ITr2UiRenderer.h and UI/Layout/

The files of UI/ that do not belong to the UI tree (windows, cursors, keys) are not checked; the
ones that do are called Tr2Ui... or ITr2Ui.... Only what a file includes itself is checked.
A directory that does not exist has nothing to check.

    python check_ui_includes.py [directory that has UI/ and Sprite2d/ in it]

Prints file:line: message for every broken rule and exits with 1 if there are any.
"""

import argparse
import re
import sys
from pathlib import Path

SOURCES = {'.c', '.cc', '.cpp', '.cxx', '.h', '.hh', '.hpp', '.hxx', '.inl', '.ipp', '.m', '.mm'}

STANDARD_HEADERS = set("""
    algorithm any array atomic bitset charconv chrono complex condition_variable deque exception
    execution filesystem forward_list fstream functional future initializer_list iomanip ios iosfwd
    iostream istream iterator limits list locale map memory memory_resource mutex new numeric
    optional ostream queue random ratio regex scoped_allocator set shared_mutex sstream stack
    stdexcept streambuf string string_view system_error thread tuple type_traits typeindex typeinfo
    unordered_map unordered_set utility valarray variant vector
    cassert cctype cerrno cfenv cfloat cinttypes climits clocale cmath csetjmp csignal cstdarg
    cstddef cstdint cstdio cstdlib cstring ctime cuchar cwchar cwctype
    assert.h ctype.h errno.h fenv.h float.h inttypes.h limits.h locale.h math.h setjmp.h signal.h
    stdarg.h stddef.h stdint.h stdio.h stdlib.h string.h time.h uchar.h wchar.h wctype.h
""".split())

RENDERER_INTERFACE = 'itr2uirenderer.h'

COMMENT_OR_STRING = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"', re.DOTALL)
INCLUDE = re.compile(r'^[ \t]*#[ \t]*(?:include|include_next|import)\b[ \t]*(.*?)[ \t\r]*$', re.MULTILINE)
UI_TREE_NAME = re.compile(r'i?tr2ui', re.IGNORECASE)


def find_includes(text):
    """Yields (line number, name, whether it is in <>); name is None if it is not spelled out."""
    def blank(match):
        # Keep strings, which include names are, and the lines that comments span.
        found = match.group()
        return found if found.startswith('"') else ' ' + '\n' * found.count('\n')

    text = COMMENT_OR_STRING.sub(blank, text.replace('\\\r\n', '\\\n').replace('\\\n', ' '))
    for match in INCLUDE.finditer(text):
        line = text.count('\n', 0, match.start()) + 1
        name = re.match(r'"([^"]+)"|<([^>]+)>', match.group(1))
        if name:
            yield line, (name.group(1) or name.group(2)).replace('\\', '/').strip(), name.group(2) is not None
        else:
            yield line, None, False


def source_files(directory, recursive=True):
    if not directory.is_dir():
        return []
    found = directory.rglob('*') if recursive else directory.glob('*')
    return sorted(path for path in found if path.is_file() and path.suffix.lower() in SOURCES)


class Checker:
    def __init__(self, root):
        self.root = root
        self.layout = root / 'UI' / 'Layout'
        self.tests = self.layout / 'tests'
        # File names, in lower case because some of the file systems do not tell the cases apart.
        self.names = {
            directory: {path.name.lower() for path in source_files(root / directory, recursive)}
            for directory, recursive in (('UI', False), ('UI/Layout', True), ('Sprite2d', True), ('Font', True))
        }

    def where(self, file, name):
        """The directory of the ones in self.names that an include comes from, or None."""
        beside = (file.parent / name).resolve()
        for directory in ('UI/Layout', 'UI', 'Sprite2d', 'Font'):
            if beside.is_file() and (self.root / directory).resolve() in beside.parents:
                return directory
        parts = name.lower().split('/')
        for directory in ('UI/Layout', 'UI', 'Sprite2d', 'Font'):
            folder = directory.lower().split('/')[-1]
            if folder in parts[:-1]:
                return directory
        for directory, names in self.names.items():
            if parts[-1] in names:
                return directory
        return None

    def check_layout(self, file, name, is_system):
        if is_system:
            if name in STANDARD_HEADERS or (self.tests in file.parents and name.startswith('gtest/')):
                return None
            return '<%s> is not a header of the C++ standard library' % name
        beside = (file.parent / name).resolve()
        own = beside if beside.is_file() else (self.layout / name).resolve()
        if own.is_file() and self.layout.resolve() in own.parents:
            if self.tests.resolve() in own.parents and self.tests not in file.parents:
                return '"%s" belongs to the tests' % name
            return None
        return '"%s" is not a header of UI/Layout/' % name

    def check_ui(self, file, name, is_system):
        directory = self.where(file, name)
        if directory in ('Sprite2d', 'Font'):
            return '%s is in %s/; the UI tree only knows ITr2UiRenderer.h' % (name, directory)
        return None

    def check_sprite2d(self, file, name, is_system):
        base = name.lower().split('/')[-1]
        if not UI_TREE_NAME.match(base) or base == RENDERER_INTERFACE:
            return None
        if self.where(file, name) in ('UI/Layout', 'Sprite2d'):
            return None
        return '%s belongs to the UI tree; Sprite2d/ only knows ITr2UiRenderer.h and UI/Layout/' % name

    def run(self):
        """Returns [(file, line, message)]."""
        ui_tree = [path for path in source_files(self.root / 'UI', False) if UI_TREE_NAME.match(path.name)]
        errors = []
        for files, check in (
                (source_files(self.layout), self.check_layout),
                (ui_tree, self.check_ui),
                (source_files(self.root / 'Sprite2d'), self.check_sprite2d)):
            for file in files:
                text = file.read_bytes().decode('utf-8', 'replace')
                for line, name, is_system in find_includes(text):
                    if name is not None:
                        message = check(file, name, is_system)
                    elif check == self.check_sprite2d:
                        message = None
                    else:
                        message = 'cannot tell what this includes'
                    if message:
                        errors.append((file, line, message))
        return errors


def main(arguments=None):
    parser = argparse.ArgumentParser(description='Checks which headers the UI tree includes.')
    parser.add_argument('root', nargs='?', type=Path, default=Path(__file__).resolve().parent.parent,
                        help='the directory that has UI/ and Sprite2d/ in it')
    root = parser.parse_args(arguments).root
    if not root.is_dir():
        parser.error('%s is not a directory' % root)
    errors = Checker(root).run()
    for file, line, message in errors:
        print('%s:%d: %s' % (file, line, message))
    print('UI includes: %s' % ('%d broken' % len(errors) if errors else 'ok'))
    return 1 if errors else 0


if __name__ == '__main__':
    sys.exit(main())
