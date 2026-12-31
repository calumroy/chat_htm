#!/usr/bin/env python3
"""Write sentence files that no engine or config was tuned on, and scaled configs.

  make_heldout.py OUT_DIR [--split gate|final]

The word lists, shapes, sizes and scaling rules were fixed before any score
was seen. Each file depends only on its name and split, so it can be rebuilt.

Splits:
  gate   for every keep or reject decision. Words are listed below. Natural
         sentences come from Aesop's fables.
  final  other words and another book. Score it once, when the work is done.

Shapes:
  crossed    sentences share their middle words. Two early words together
             determine the ending.
  phrases    phrases of two to four words recombine in any order.
  unrelated  words are drawn at random, so sentences share words by chance.
  natural    sentences from a book, with words of any length.
  framed     eight written sentences in pairs that differ in a few words.
"""
import argparse
import copy
import random
from pathlib import Path

HERE = Path(__file__).resolve().parent

# Three to five letters, because a base network reads five letters per word.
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

FRAMED = [
    "a man is in the kitchen and he makes a pot of coffee",
    "a man is in the garden and he waters a bed of roses",
    "a woman is at the station and she reads a letter to me",
    "a woman is at the harbour and she watches a ship go by",
    "we go to the library on monday to study old history books",
    "we go to the theatre on friday to see an exciting new play",
    "it is so cold in winter that the river turns to ice",
    "it is so warm in summer that the children swim all day",
]

# (sentences, words per sentence). The base network takes them all.
SYNTHETIC = ((4, 10), (8, 10), (16, 10), (32, 10), (8, 20), (8, 30))
# (sentences, shortest, longest)
BOOK = ((8, 10, 14), (16, 10, 14), (8, 20, 28))
DRAWS = 3


def crossed(rng, vocabulary, n, length):
    words = rng.sample(vocabulary, len(vocabulary))
    take = lambda k: [words.pop() for _ in range(k)]
    side = 2
    while side * side < n:
        side += 1
    first, subjects, verbs = take(1), take(side), take(side)
    middle, link = take((length - 4) // 2), take(length - 5 - (length - 4) // 2)
    places, endings = take(n), take(n)
    pairs = [(a, b) for b in verbs for a in subjects][:n]
    return [first + [a, b] + middle + [places[i]] + link + [endings[i]] for i, (a, b) in enumerate(pairs)]


def phrases(rng, vocabulary, n, length):
    words = rng.sample(vocabulary, 24)
    chunks = [[rng.choice(words) for _ in range(rng.randint(2, 4))] for _ in range(12)]
    out = []
    for _ in range(n):
        sentence = []
        while len(sentence) < length:
            sentence += rng.choice(chunks)
        out.append(sentence[:length])
    return out


def unrelated(rng, vocabulary, n, length):
    words = rng.sample(vocabulary, 40)
    return [[rng.choice(words) for _ in range(length)] for _ in range(n)]


def identified(lines):
    """True if every sentence differs from the rest at least two words before its end."""
    starts = [tuple(s[:-2]) for s in lines]
    return all(sum(t[:len(s)] == s for t in starts) == 1 for s in starts)


def draw(shape, vocabulary, n, length, key):
    for attempt in range(1000):
        lines = shape(random.Random(f"{key}-{attempt}"), vocabulary, n, length)
        if identified(lines):
            return lines
    raise RuntimeError(f"no usable draw for {key}")


def book(split):
    name = {"gate": "aesop", "final": "oz"}[split]
    lines = (HERE / "data" / f"{name}.txt").read_text().splitlines()
    return [line.split() for line in lines if not line.startswith("#")]


def vocabulary(split):
    if split == "gate":
        return SHORT
    words = {w for s in book("final") for w in s if 3 <= len(w) <= 5}
    return sorted(words - set(SHORT))


def sentence_files(split):
    """Return {file name: list of sentences}."""
    files = {}
    words = vocabulary(split)
    for shape in (crossed, phrases, unrelated):
        for n, length in SYNTHETIC:
            for d in range(DRAWS):
                name = f"{shape.__name__}_n{n}_len{length}_d{d}"
                files[name] = draw(shape, words, n, length, f"{split}-{name}")
    for n, low, high in BOOK:
        fitting = [s for s in book(split) if low <= len(s) <= high]
        for d in range(DRAWS):
            name = f"natural_n{n}_len{(low + high) // 2}_d{d}"
            files[name] = draw(lambda rng, pool, k, _: rng.sample(pool, k), fitting, n, 0, f"{split}-{name}")
    if split == "gate":
        files["framed_n8_len12_d0"] = [s.split() for s in FRAMED]
    return files


def scaled_configs(base):
    """Change the size only. Keep every learning rate, threshold and winner count."""
    configs = {"base": base}

    def fit(layers):
        for below, layer in zip(layers, layers[1:]):
            layer["overlap"].update(
                pot_width=below["columns"]["cols"] * below["sequence_memory"]["cells_per_column"],
                pot_height=below["columns"]["rows"])

    wide = copy.deepcopy(base)  # twice the columns in every layer
    for layer in wide["layers"]:
        layer["columns"]["cols"] *= 2
        layer["inhibition"]["width"] *= 2
    fit(wide["layers"])
    configs["wide"] = wide

    cells = copy.deepcopy(base)  # twice the cells in every layer
    for layer in cells["layers"]:
        layer["sequence_memory"]["cells_per_column"] *= 2
    fit(cells["layers"])
    configs["cells"] = cells

    three = copy.deepcopy(base)  # one more layer with the settings of the last
    three["layers"].append(copy.deepcopy(three["layers"][-1]))
    three["layers"][-1]["name"] = "Layer2_Abstraction"
    fit(three["layers"])
    configs["three"] = three

    tall = copy.deepcopy(base)  # ten letters per word instead of five
    tall["layers"][0]["input"]["rows"] *= 2
    tall["layers"][0]["columns"]["rows"] *= 2
    fit(tall["layers"])
    configs["tall"] = tall
    return configs


def main():
    p = argparse.ArgumentParser()
    p.add_argument("out", type=Path)
    p.add_argument("--split", choices=("gate", "final"), default="gate")
    a = p.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    for name, lines in sentence_files(a.split).items():
        (a.out / f"{name}.txt").write_text("".join(" ".join(s) + "\n" for s in lines))


if __name__ == "__main__":
    main()
