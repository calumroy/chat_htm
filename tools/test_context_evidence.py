import random
import unittest
from collections import Counter

from context_evidence import Evidence, LAGS, resolve


def control(case, seed, states=2, margin=2):
    """Offer two forecasts for one current state. Only one can be correct."""
    rng = random.Random(seed)
    evidence = Evidence(256, margin)
    counts = Counter()
    for t in range(4096):
        details = {f"lag{n}": rng.randrange(states) for n in LAGS}
        forecasts = [evidence.suspect(0, details, target) for target in range(2)]
        ending = {"random": rng.randrange(2), "common": 0, "branch": details["lag5"] % 2}[case]
        outcomes = {ending: 1, 1 - ending: -1}
        if t >= 256:
            for target, value in outcomes.items():
                for mode in forecasts[target]:
                    counts[mode, value] += 1
        evidence.learn(0, details, outcomes)
    return counts


class EvidenceTests(unittest.TestCase):
    def test_exclude_continuations_and_bursts(self):
        self.assertEqual(resolve({0, 1, 4, 9}, {0, 4, 9}, {0}, {1}, 4), {1: -1, 9: 1})

    def test_no_split_on_one_error_or_without_competing_success(self):
        model = Evidence(4, 2)
        a, b = {"lag1": 1}, {"lag1": 2}
        model.learn(0, a, {3: -1})
        model.learn(0, b, {3: 1})
        model.learn(0, b, {3: 1})
        self.assertFalse(model.suspect(0, a, 3))
        model.learn(0, a, {3: -1})
        self.assertEqual(model.suspect(0, a, 3), {"lag1", "any", "consistent"})
        self.assertFalse(model.suspect(1, a, 3))
        self.assertFalse(model.suspect(0, a, 4))
        for _ in range(4):
            model.learn(0, a, {3: -1})
        self.assertFalse(model.suspect(0, a, 3))
        self.assertFalse(model.hits)

    def test_mixed_evidence_is_not_consistent(self):
        model = Evidence(6, 2)
        for key, outcome in [(1, 1), (1, -1), (1, -1), (1, -1), (2, 1), (2, 1)]:
            model.learn(0, {"lag2": key}, {3: outcome})
        self.assertEqual(model.suspect(0, {"lag2": 1}, 3), {"lag2", "any"})

    def test_controls(self):
        for case in ("common", "branch", "random"):
            counts = control(case, 31013)
            if case == "branch":
                self.assertEqual(counts["consistent", -1], 3840)
            else:
                self.assertEqual(counts["consistent", -1], 0)
            self.assertEqual(counts["consistent", 1], 0)
            if case == "random":
                self.assertGreater(counts["any", 1], 0)

    def test_rare_histories_can_look_consistent_by_chance(self):
        counts = control("random", 31013, states=64)
        self.assertGreater(counts["consistent", 1], 0)


if __name__ == "__main__":
    unittest.main()
