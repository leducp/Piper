"""Runs every Python example of py_bindings/README.md."""

import contextlib
import io
import os
import pathlib
import re
import shutil
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


class TestReadme(unittest.TestCase):
    def test_examples_run(self):
        text = (ROOT / "py_bindings" / "README.md").read_text(encoding="utf-8")
        examples = re.findall(r"^```python\n(.*?)^```", text, re.M | re.S)
        self.assertGreater(len(examples), 3)

        demo = "examples/filter_demo/filter_demo.piper"
        previous = os.getcwd()
        with tempfile.TemporaryDirectory() as folder:
            for copy in (demo, "pipelines/filter_demo.piper"):
                target = pathlib.Path(folder, copy)
                target.parent.mkdir(parents=True)
                shutil.copy(ROOT / demo, target)
            os.chdir(folder)
            try:
                for i, example in enumerate(examples):
                    with self.subTest(example=i), contextlib.redirect_stdout(io.StringIO()):
                        scope = {}
                        exec(compile(example, f"README example {i}", "exec"), scope)
                        scope.clear()
            finally:
                os.chdir(previous)


if __name__ == "__main__":
    unittest.main()
