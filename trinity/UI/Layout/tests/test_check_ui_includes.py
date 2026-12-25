# Copyright (c) 2026 CCP ehf.
"""Tests for check_ui_includes.py. Run with python, or with pytest."""

import contextlib
import io
import sys
import tempfile
import unittest
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
import check_ui_includes  # noqa: E402


class CheckUiIncludesTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.write('UI/Layout/Tr2UiLayout.h', '#include <vector>\n')
        self.write('Sprite2d/Tr2Sprite2dContainer.h', '#include "Tr2UiLayout.h"\n')
        self.write('Font/Tr2FontMeasurer.h', '')

    def write(self, name, text):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(text.encode('utf-8'))

    def check(self):
        """Returns the exit code and what was printed, with / in the paths."""
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            code = check_ui_includes.main([str(self.root)])
        return code, output.getvalue().replace('\\', '/')

    def assert_ok(self):
        code, output = self.check()
        self.assertEqual(code, 0, output)

    def assert_broken(self, *places):
        code, output = self.check()
        self.assertEqual(code, 1, output)
        for place in places:
            self.assertIn('/%s: ' % place, output)
        self.assertIn('%d broken' % len(places), output)

    def test_the_real_sources_pass(self):
        with contextlib.redirect_stdout(io.StringIO()) as output:
            code = check_ui_includes.main([])
        self.assertEqual(code, 0, output.getvalue())

    def test_missing_directories_pass(self):
        with tempfile.TemporaryDirectory() as empty, contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(check_ui_includes.main([empty]), 0)

    def test_layout_can_include_the_standard_library_and_itself(self):
        self.write('UI/Layout/Tr2UiLayout.cpp', '#include "Tr2UiLayout.h"\n#include <cmath>\n')
        self.write('UI/Layout/tests/Test.cpp', '#include <gtest/gtest.h>\n#include "Tr2UiLayout.h"\n')
        self.assert_ok()

    def test_layout_cannot_include_blue(self):
        self.write('UI/Layout/Tr2UiLayout.cpp', '#include "Tr2UiLayout.h"\r\n\r\n#include <Blue.h>\r\n')
        self.assert_broken('UI/Layout/Tr2UiLayout.cpp:3')
        self.write('UI/Layout/Tr2UiLayout.cpp', '#include "Blue.h"\n')
        self.assert_broken('UI/Layout/Tr2UiLayout.cpp:1')

    def test_layout_cannot_include_python_or_the_rest_of_trinity(self):
        self.write('Tr2RenderContext.h', '')
        self.write('UI/Layout/Tr2UiText.h',
                   '#include <Python.h>\n'
                   '#include "../../Tr2RenderContext.h"\n'
                   '#  include "StdAfx.h"\n'
                   '#include "../../Sprite2d/Tr2Sprite2dContainer.h"\n'
                   '#include SOME_HEADER\n')
        self.assert_broken(*('UI/Layout/Tr2UiText.h:%d' % line for line in range(1, 6)))

    def test_only_the_layout_tests_can_include_gtest(self):
        self.write('UI/Layout/tests/TestTree.h', '')
        self.write('UI/Layout/Tr2UiText.cpp', '#include <gtest/gtest.h>\n#include "tests/TestTree.h"\n')
        self.assert_broken('UI/Layout/Tr2UiText.cpp:1', 'UI/Layout/Tr2UiText.cpp:2')

    def test_comments_do_not_count(self):
        self.write('UI/Layout/Tr2UiText.h',
                   '// #include "Blue.h"\n/*\n#include "Blue.h"\n*/\nconst char* s = "/*";\n#include "Blue.h" // why\n')
        self.assert_broken('UI/Layout/Tr2UiText.h:6')

    def test_the_ui_tree_can_include_layout_and_blue(self):
        self.write('UI/ITr2UiRenderer.h', '')
        self.write('UI/Tr2UiNode.h', '#include <Blue.h>\n#include "ITr2UiRenderer.h"\n#include "Layout/Tr2UiLayout.h"\n')
        self.assert_ok()

    def test_the_ui_tree_cannot_include_sprite2d_or_font(self):
        self.write('UI/Tr2UiScene.cpp',
                   '#include "Sprite2d/Tr2Sprite2dScene.h"\n'
                   '#include "Tr2Sprite2dContainer.h"\n'
                   '#include "../font/Tr2FontMeasurer.h"\n'
                   '#include <Tr2FontMeasurer.h>\n')
        self.assert_broken(*('UI/Tr2UiScene.cpp:%d' % line for line in range(1, 5)))

    def test_the_other_files_of_ui_are_not_checked(self):
        self.write('UI/Tr2MainWindow.cpp', '#include "Sprite2d/Tr2Sprite2dContainer.h"\n')
        self.assert_ok()

    def test_sprite2d_can_include_the_interface_and_layout(self):
        self.write('Sprite2d/Tr2UiSprite2dRenderer.h', '#include "UI/ITr2UiRenderer.h"\n#include "Font/Tr2FontMeasurer.h"\n')
        self.write('Sprite2d/Tr2UiSprite2dRenderer.cpp', '#include "Tr2UiSprite2dRenderer.h"\n#include "UI/Layout/Tr2UiLayout.h"\n')
        self.assert_ok()

    def test_sprite2d_cannot_include_nodes_or_the_scene(self):
        self.write('UI/Tr2UiScene.h', '')
        self.write('Sprite2d/Tr2Sprite2dContainer.cpp',
                   '#include "Tr2UiScene.h"\n'
                   '#include "UI/Tr2UiContainerNode.h"\n'
                   '#include "../UI/Tr2UiScene.h"\n')
        self.assert_broken(*('Sprite2d/Tr2Sprite2dContainer.cpp:%d' % line for line in range(1, 4)))


if __name__ == '__main__':
    unittest.main()
