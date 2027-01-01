import contextlib
import io
import unittest

from context_trace import compare, decode, shared, summarise


class TraceTests(unittest.TestCase):
    # Two cells per column, three slots per cell. Segment six predicts cell two.
    first = "1 2 0 1 0 5 2 1 3 c0,3,3,0 c1,0,0,1 s6,0,1,3"
    second = "1 2 1 1 0 6 2 1 3 c0,1,1,0 c1,2,2,1 s6,0,1,3"

    def test_shared_counts_observations_across_labels(self):
        self.assertEqual(shared([(0, 1), (0, 1), (1, 1), (2, 2)]), 3)
        self.assertEqual(shared([(0, 1), (0, 1)]), 0)

    def test_replay_excludes_distinguishing_cells(self):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            compare([self.first, self.second], 1, 0, 5, 6)
        self.assertIn("5 6 s 3 2 1 2", out.getvalue())
        self.assertIn("6 6 s 3 2 1 2", out.getvalue())

    def test_threshold_is_strict(self):
        with self.assertRaisesRegex(ValueError, "Prediction mismatch"):
            decode(self.first.replace("s6,0,1,3", "s6,0,3"))

    def test_missing_and_duplicate_steps(self):
        with self.assertRaises(ValueError):
            compare([self.first], 1, 0, 5, 6)
        with self.assertRaises(ValueError):
            summarise([self.first, self.first], 1)


if __name__ == "__main__":
    unittest.main()
