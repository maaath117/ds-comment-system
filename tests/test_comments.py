"""从仓库根目录运行 python tests/test_comments.py comments/comment_system.exe"""
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest

program = Path(sys.argv[1]).resolve()
encoding = sys.argv[2] if len(sys.argv) > 2 else "utf-8"
chain = [1, "主评", "甲", 2, 1, "一层", "乙", 2, 2, "二层", "甲", 2, 3, "三层", "丙"]


class CommentTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.cwd = Path(folder.name)

    def enter(self, *lines):
        result = subprocess.run([str(program)], cwd=self.cwd, encoding=encoding,
                                input="\n".join(map(str, lines)) + "\n",
                                capture_output=True, timeout=5, check=True)
        self.assertIn("再见", result.stdout)
        return result.stdout

    def test_empty(self):
        out = self.enter(3, 2, 1, 5, 1, 6, 1, 7, 0)
        self.assertIn("暂无评论", out)
        self.assertEqual(out.count("未找到ID"), 3)
        self.assertIn("平均每主评论回复数：0.00", out)

    def test_roots_only(self):
        out = self.enter(1, "好", "A", 1, "赞", "B", 7, 0)
        self.assertIn("主评论数量：2\n总评论数量：2", out)
        self.assertIn("平均每主评论回复数：0.00", out)
        self.assertIn("最大回复深度：0", out)

    def test_depth_and_indentation(self):
        out = self.enter(*chain, 2, 4, 3, 7, 0)
        self.assertIn("超过最大嵌套深度", out)
        self.assertIn("总评论数量：4", out)
        self.assertIn("最大回复深度：3", out)
        rows = re.findall(r"^( *)\[.\] (.*?) \(点赞", out, re.M)
        self.assertEqual(rows, [("", "主评"), ("  ", "一层"), ("    ", "二层"), ("      ", "三层")])

    def test_search_id_and_author(self):
        out = self.enter(*chain, 1, "另一个话题", "甲", 4, 1, 3, 1, 99, 2, "甲", 2, "丁", 0, 0)
        self.assertIn("未找到ID为 99", out)
        self.assertIn("丁 的评论（共 0 条）", out)
        subtree, matches = out.split("甲 的评论（共 3 条）")
        self.assertEqual(re.findall(r"\[.\] (.*?) \(点赞", subtree), ["二层", "三层"])
        self.assertEqual(re.findall(r"\[.\] (.*?) \(点赞", matches), ["主评", "二层", "另一个话题"])

    def test_like_and_stats(self):
        out = self.enter(*chain, 1, "另一条", "丁", 6, 2, 6, 2, 3, 7, 0)
        self.assertIn("点赞: 2, ID: 2", out)
        self.assertIn("主评论数量：2\n总评论数量：5", out)
        self.assertIn("平均每主评论回复数：1.50", out)

    def test_delete_leaf_subtree_and_root(self):
        out = self.enter(*chain, 1, "保留", "丁", 2, 1, "旁支", "丁",
                         5, 4, 7, 5, 2, 7, 3, 5, 1, 7, 1, "新评", "丁", 3, 0)
        self.assertEqual(re.findall(r"总评论数量：(\d+)", out), ["5", "3", "1"])
        self.assertEqual(re.findall(r"点赞: \d+, ID: (\d+)", out), ["1", "6", "5", "5", "7"])

    def test_growth_and_over_100_matches(self):
        lines = [1, "根", "甲"] + [2, 1, "回复", "甲"] * 130 + [1, "主评", "甲"] * 10
        out = self.enter(*lines, 4, 2, "甲", 0, 7, 0)
        self.assertIn("甲 的评论（共 141 条）", out)
        self.assertEqual(out.count("[甲]"), 141)
        self.assertIn("主评论数量：11", out)

    def test_invalid_input_and_eof(self):
        out = self.enter("1x", 1, " ", "x" * 512, "x" * 511, "a" * 64, "a" * 63, 3, 6,
                         "-1", "9" * 25, 1, 1, "未录完")
        self.assertIn("[" + "a" * 63 + "] " + "x" * 511, out)
        self.assertEqual(out.count("添加成功"), 1)
        self.assertIn("点赞成功", out)

    def test_sort_and_tree(self):
        out = self.enter(1, "A", "甲", 1, "B", "乙", 2, 1, "C", "丙", 2, 1, "D", "丁",
                         6, 1, 6, 3, 8, 1, 2, 5, 0, 0)
        self.assertEqual(re.findall(r"点赞: \d+, ID: (\d+)", out),
                         list("1342" + "2143" + "2143"))
        self.assertIn("|-- [丁]", out)

    def test_save_reload(self):
        self.enter(*chain, 1, "临时", "戊", 8, 3, 0, 5, 5, 6, 2, 8, 3, 0, 0)
        out = self.enter(8, 4, 0, 3, 7, 1, "新评论", "乙", 0)
        self.assertIn("加载成功", out)
        self.assertIn("点赞: 1, ID: 2", out)
        self.assertIn("最大回复深度：3", out)
        self.assertIn("总评论数量：4", out)
        self.assertIn("添加成功！ID: 6", out)

    def test_bad_file_keeps_current_tree(self):
        for data in ["", "COMMENTS-1\n4\n2\n0\n1\n0\n10\nA\nB\n",
                     "COMMENTS-1\n4\n2\n0\n1\n0\n10\nA\nB\n1\n1\n0\n10\nC\nD\n"]:
            (self.cwd / "comments.txt").write_text(data, encoding=encoding)
            out = self.enter(1, "保留", "甲", 8, 4, 0, 3, 0)
            self.assertIn("加载失败", out)
            self.assertIn("[甲] 保留", out)


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]], verbosity=2)
