#!/usr/bin/env python3
"""Write held-out sentence files and larger network configs.

The word lists, shapes and scaling rules were fixed before any score was seen.
No word below occurs in tests/test_data/sentence_capacity*.txt.

  make_heldout.py OUT_DIR [BASE_CONFIG]
"""
import copy
import random
import sys
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[2]

# Three to five letters, the only word lengths in the current fixtures.
SHORT = """
able army away back bank bear beat bell bend bird blue boat body bold bone book boot born bowl brave bread
brick broom build bulb burn bush busy cabin cage cake calm candy cape card care cart case cave chair chalk
chase cheap chess chief child clay clean clock cloth cloud coat coin cook cool copy coral couch count crab
crane creek crowd crown curve dance dark dawn deep deer desk dirt dish door down dream dress drive drum duck
dust eagle early earth edge empty fair faith fall fence fern field fire fish flag flame float floor flour
flute folk fork forest frame frost fruit gate ghost giant gift glass globe glove goat gold grape grass gray
green guard guide hair hand harp hawk heart heavy hill hold honey horn horse hotel house hunt iron island ivory
jade jewel joke judge juice jump keen kite knife knot lace lamp large leaf lemon light lion loaf long loud
""".split()
SHORT = sorted({w for w in SHORT if 3 <= len(w) <= 5})

# One to ten letters, in ordinary proportions.
NATURAL = [
    "a man is in the kitchen and he makes a pot of coffee",
    "a man is in the garden and he waters a bed of roses",
    "a woman is at the station and she reads a letter to me",
    "a woman is at the harbour and she watches a ship go by",
    "we go to the library on monday to study old history books",
    "we go to the theatre on friday to see an exciting new play",
    "it is so cold in winter that the river turns to ice",
    "it is so warm in summer that the children swim all day",
]


def crossed(rng, n, length):
    """Sentences share their middle words. Two early words together pick the ending.

    This is the shape of the current fixtures with new words.
    """
    words = rng.sample(SHORT, len(SHORT))
    take = lambda k: [words.pop() for _ in range(k)]
    side = 2
    while side * side < n:
        side += 1
    first, subjects, verbs = take(1), take(side), take(side)
    middle, link = take((length - 4) // 2), take(length - 5 - (length - 4) // 2)
    places, endings = take(n), take(n)
    pairs = [(a, b) for b in verbs for a in subjects][:n]
    return [first + [a, b] + middle + [places[i]] + link + [endings[i]] for i, (a, b) in enumerate(pairs)]


def unrelated(rng, n, length):
    """Each word is drawn at random from a small list, so sentences share words by chance."""
    words = rng.sample(SHORT, 40)
    return [[rng.choice(words) for _ in range(length)] for _ in range(n)]


def scaled_configs(base):
    """Change the size only. Keep every learning rate and every threshold."""
    configs = {"base": base}

    wide = copy.deepcopy(base)
    top = wide["layers"][1]
    top["columns"] = {"rows": 10, "cols": 80}
    top["inhibition"].update(width=80, height=10)
    configs["wide"] = wide  # four times the Layer 1 columns, same 12 winners

    deep_cells = copy.deepcopy(base)
    deep_cells["layers"][1]["sequence_memory"]["cells_per_column"] = 8
    configs["cells"] = deep_cells  # twice the Layer 1 cells

    three = copy.deepcopy(base)
    third = copy.deepcopy(three["layers"][1])
    third["name"] = "Layer2_Abstraction"
    cells = three["layers"][1]["sequence_memory"]["cells_per_column"]
    third["overlap"].update(pot_width=three["layers"][1]["columns"]["cols"] * cells,
                            pot_height=three["layers"][1]["columns"]["rows"])
    three["layers"].append(third)
    configs["three"] = three  # a third layer that repeats the Layer 1 settings

    tall = copy.deepcopy(base)  # ten letters per word instead of five
    tall["layers"][0]["input"]["rows"] = 10
    tall["layers"][0]["columns"]["rows"] = 10
    tall["layers"][1]["overlap"]["pot_height"] = 10
    configs["tall"] = tall
    return configs


def main():
    out = Path(sys.argv[1])
    base = yaml.safe_load(Path(sys.argv[2] if len(sys.argv) > 2 else
                               ROOT / "configs/word_rows_2layer_text.yaml").read_text())
    out.mkdir(parents=True, exist_ok=True)
    known = set()
    for path in (ROOT / "tests/test_data").glob("sentence_capacity*.txt"):
        known |= set(path.read_text().split())
    assert not known & set(SHORT), known & set(SHORT)
    for shape in (crossed, unrelated):
        for n, length in ((4, 10), (8, 10), (16, 10), (4, 20)):
            for draw in range(5):
                rng = random.Random(f"{shape.__name__}-{n}-{length}-{draw}")
                lines = shape(rng, n, length)
                assert all(len(s) == length for s in lines)
                name = f"{shape.__name__}_n{n}_len{length}_d{draw}.txt"
                (out / name).write_text("".join(" ".join(s) + "\n" for s in lines))
    (out / "natural_n8.txt").write_text("\n".join(NATURAL) + "\n")
    for name, cfg in scaled_configs(base).items():
        (out / f"{name}.yaml").write_text(yaml.safe_dump(cfg, sort_keys=False))


if __name__ == "__main__":
    main()
