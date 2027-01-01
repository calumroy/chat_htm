import unittest

from pool_scores import closest, pool, score


class PoolScores(unittest.TestCase):
    def test_empty_and_tied_predictions_abstain(self):
        refs = {0: {4}, 1: {5}}
        for columns in [set(), {7}, {4, 5}]:
            self.assertIsNone(closest(refs, columns))
        self.assertEqual(pool([{4, 5}, {4, 6}]), {4})

    def test_active_cells_alone_distinguish_histories_in_same_column(self):
        lines = []
        for epoch in (1, 2):
            for label in (0, 1):
                for pos in range(1, 5):
                    mask = 1 << label
                    lines.append(f"1 {epoch} {label} {pos} 1 {len(lines)+1} 0 0 0 c1,{mask},0,0")
        result = score(lines, 1, 2, False)[1]
        self.assertEqual(result["active_joint"], 2)
        self.assertEqual(result["active_prefix"], 2)
        self.assertEqual(result["forecast"], 0)
        # Replace only the last prefix frame with a tie. The suffix stays correct.
        for i in (9, 13):
            lines[i] = lines[i].split(" c")[0] + " c1,3,0,0"
        result = score(lines, 1, 2, False)[1]
        self.assertEqual(result["active_recognised"], 2)
        self.assertEqual(result["active_forecast"], 0)
        self.assertEqual(result["prefix_joint"], 0)

    def test_no_lookahead_or_reference_drift(self):
        data = []
        for epoch in [1, 2, 3]:
            for label in [0, 1]:
                for pos in range(1, 5):
                    # Swap the observed ending only during the middle pass.
                    win = label if pos <= 2 else 2 + (label ^ (epoch == 2))
                    # At the split predict the original ending. After the
                    # split predict the opposite, which the scorer must ignore.
                    pred = 2 + (label if pos == 2 else 1-label)
                    data.append(f"7 {epoch} {label} {pos} 1 {len(data)+1} 2 0 1 "
                                f"c{win},1,1,0 c{pred},0,0,1")
        result = score(data, 1, 2, False)[7]
        self.assertEqual(result["forecast"], 4)
        self.assertEqual(result["recognised"], 2)
        self.assertEqual(result["chain"], 2)
        with self.assertRaises(ValueError):
            score(data[:-1], 1, 2, False)
